// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Data.hpp"
#include "Dump.hpp"
#include "OGNAprs.hpp"
#include "OGNClient.hpp"
#include "OGNDeviceDatabase.hpp"
#include "Sender.hpp"
#include "Serialiser.hpp"
#include "TimeOfDay.hpp"
#include "TrafficCookie.hpp"
#include "Tracking/SkyLines/Assemble.hpp"
#include "Tracking/SkyLines/Server.hpp"
#include "Tracking/SkyLines/Protocol.hpp"
#include "Tracking/SkyLines/Import.hpp"
#include "util/ByteOrder.hxx"
#include "event/Loop.hxx"
#include "event/CoarseTimerEvent.hxx"
#include "event/SignalMonitor.hxx"
#include "event/net/cares/Channel.hxx"
#include "net/IPv4Address.hxx"
#include "net/IPv6Address.hxx"
#include "net/ToString.hxx"
#include "io/FileOutputStream.hxx"
#include "io/FileReader.hxx"
#include "util/PrintException.hxx"
#include "util/Exception.hxx"
#include "util/Compiler.h"
#include "util/ScopeExit.hxx"
#include "util/EnvParser.hpp"

#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iomanip>
#include <iterator>
#include <memory>
#include <optional>
#include <unordered_map>

#include <signal.h>

// TODO: review these settings
static constexpr double TRAFFIC_RANGE = 50000;
static constexpr double THERMAL_RANGE = 50000;

/** Max |target − client| altitude [m] when relaying traffic to a client. */
static constexpr int MAX_TRAFFIC_ALTITUDE_SEPARATION = 5000;

static constexpr std::chrono::steady_clock::duration MAX_TRAFFIC_AGE =
  std::chrono::minutes(15);
static constexpr std::chrono::steady_clock::duration MAX_OGN_TRAFFIC_AGE =
  std::chrono::minutes(2);
static constexpr std::chrono::steady_clock::duration MAX_THERMAL_AGE =
  std::chrono::minutes(30);

static constexpr std::chrono::steady_clock::duration REQUEST_EXPIRY =
  std::chrono::minutes(5);

static constexpr std::chrono::steady_clock::duration TRAFFIC_PUSH_INTERVAL =
  std::chrono::seconds(15);

static constexpr unsigned MAX_TRAFFIC_TARGETS_PER_RESPONSE = 64;

using std::cout;
using std::cerr;
using std::endl;

static uint32_t
MsUtcMidnight() noexcept
{
  using namespace std::chrono;
  const auto ms = duration_cast<milliseconds>(
                    system_clock::now().time_since_epoch())
                    .count();
  constexpr auto day_ms = 24LL * 60 * 60 * 1000;
  return uint32_t(ms % day_ms);
}

/**
 * Whether a fix with @p time_of_day_ms arrived after a newer fix from
 * the same @p client, e.g. because UDP reordered the packets.
 */
[[gnu::pure]]
static bool
IsReorderedFix(const CloudClient *client, uint32_t time_of_day_ms) noexcept
{
  return client != nullptr && client->time_of_day_valid &&
    IsLateFix(time_of_day_ms, client->time_of_day_ms);
}

/**
 * Whether @p target is traffic relevant to a client at @p client_location
 * and @p client_altitude: within #TRAFFIC_RANGE horizontally and within
 * #MAX_TRAFFIC_ALTITUDE_SEPARATION vertically when both altitudes are known.
 */
[[gnu::pure]]
static bool
IsTrafficRelevantToClient(const GeoPoint &client_location,
                          int client_altitude,
                          const GeoPoint &target_location,
                          int target_altitude,
                          bool target_altitude_valid) noexcept
{
  if (!target_location.IsValid())
    return false;

  if (client_location.Distance(target_location) > TRAFFIC_RANGE)
    return false;

  if (client_altitude < 0) {
    /* Without own altitude, drop targets that report altitude (e.g.
       high-altitude ADSB) instead of relaying the full horizontal set. */
    return !target_altitude_valid;
  }

  if (!target_altitude_valid)
    return false;

  const int separation = target_altitude - client_altitude;
  return separation <= MAX_TRAFFIC_ALTITUDE_SEPARATION &&
    separation >= -MAX_TRAFFIC_ALTITUDE_SEPARATION;
}

/**
 * Source address of a located traffic reply.  4096 slots, each about
 * 160 bytes, so the map stays around 640 kB.
 */
struct LocatedReplyKey {
  static constexpr std::size_t MAX_ADDRESS = 128;

  uint8_t size = 0;
  std::array<std::byte, MAX_ADDRESS> data{};

  static LocatedReplyKey From(SocketAddress address) noexcept {
    LocatedReplyKey key;
    if (address.IsNull() || address.GetSize() <= 0)
      return key;

    auto n = std::size_t(address.GetSize());
    if (n > MAX_ADDRESS)
      n = MAX_ADDRESS;
    key.size = uint8_t(n);
    std::memcpy(key.data.data(), address.GetAddress(), n);
    return key;
  }

  bool operator==(const LocatedReplyKey &other) const noexcept {
    return size == other.size &&
      std::memcmp(data.data(), other.data.data(), size) == 0;
  }
};

struct LocatedReplyKeyHash {
  [[nodiscard]]
  std::size_t operator()(const LocatedReplyKey &key) const noexcept {
    /* 64-bit FNV-1a, also where std::size_t has 32 bits */
    uint64_t hash = 14695981039346656037ull;
    for (uint8_t i = 0; i < key.size; ++i) {
      hash ^= uint64_t(key.data[i]);
      hash *= 1099511628211ull;
    }
    return std::size_t(hash);
  }
};

class CloudServer final
  : public SkyLinesTracking::Server,
    CloudData,
    public OGNAprsHandler {
  const AllocatedPath db_path;

  Cares::Channel cares_channel;

  CoarseTimerEvent save_timer, expire_timer;
  CoarseTimerEvent ogn_expire_timer;

  std::unique_ptr<OGNClient> ogn_client;

  /**
   * Which aircraft must not be forwarded to OGN; loaded from the file
   * named by XCS_CLOUD_OGN_DDB, which a cron job downloads from
   * ddb.glidernet.org before sending SIGHUP.
   */
  OGNDeviceDatabase ogn_ddb;

  std::array<std::byte, TRAFFIC_COOKIE_SECRET_SIZE> cookie_secret;

  /** One reply time per source address.  See #LocatedReplyKey. */
  static constexpr std::size_t MAX_LOCATED_REPLY_SLOTS = 4096;
  std::unordered_map<LocatedReplyKey,
                     std::chrono::steady_clock::time_point,
                     LocatedReplyKeyHash> located_reply_at;

  /**
   * After the cookie matches: at most one snapshot per address per
   * 5 seconds.  A forged packet never reaches this map.
   */
  bool AllowLocatedReply(SocketAddress address) noexcept;

public:
  CloudServer(AllocatedPath &&_db_path, EventLoop &event_loop,
              SocketAddress bind_address, bool enable_ogn)
    :SkyLinesTracking::Server(event_loop, bind_address),
     db_path(std::move(_db_path)),
     cares_channel(event_loop),
     save_timer(event_loop, BIND_THIS_METHOD(OnSaveTimer)),
     expire_timer(event_loop, BIND_THIS_METHOD(OnExpireTimer)),
     ogn_expire_timer(event_loop, BIND_THIS_METHOD(OnOgnExpireTimer)),
     cookie_secret(ReadTrafficCookieSecret())
  {
#ifndef _WIN32
    SignalMonitorRegister(SIGINT, BIND_THIS_METHOD(OnQuitSignal));
    SignalMonitorRegister(SIGTERM, BIND_THIS_METHOD(OnQuitSignal));
    SignalMonitorRegister(SIGQUIT, BIND_THIS_METHOD(OnQuitSignal));

    SignalMonitorRegister(SIGHUP, BIND_THIS_METHOD(OnReloadSignal));
    SignalMonitorRegister(SIGUSR1, BIND_THIS_METHOD(OnDumpSignal));
#endif

    ScheduleSave();

    /* OGN: with the default login "N0CALL" the server only receives.
       To forward the fixes of pilots who agreed (OGNXCS), set
       XCS_CLOUD_OGN_USER=XCSOAR with its APRS-IS passcode in
       XCS_CLOUD_OGN_PASS, and XCS_CLOUD_OGN_DDB to a file a cron job
       refreshes from https://ddb.glidernet.org/download/ before
       sending SIGHUP; without that file nothing is forwarded. */
    if (enable_ogn) {
      std::string host{GetEnvString("XCS_CLOUD_OGN_HOST", "aprs.glidernet.org")};
      const unsigned port = unsigned(
        GetEnvInt("XCS_CLOUD_OGN_PORT", 10152, 1, 65535));
      std::string user{GetEnvString("XCS_CLOUD_OGN_USER", "N0CALL")};
      std::string pass{GetEnvString("XCS_CLOUD_OGN_PASS", "-1")};

      const bool user_configured = user != "N0CALL";

      cout << "OGN\tenabled\thost=" << host << "\tport=" << port
           << "\tuser=" << (user_configured ? "configured" : "default")
           << endl;

      LoadOGNDeviceDatabase();

      ogn_client = std::make_unique<OGNClient>(
        event_loop, cares_channel, *this,
        std::move(host), port, std::move(user), std::move(pass));
      ogn_client->Start();
      ScheduleOgnExpire();
    } else
      cout << "OGN\tdisabled" << endl;
  }

  ~CloudServer() noexcept
  {
    if (ogn_client != nullptr)
      ogn_client->Stop();
  }

  void Load();
  void Save();

  void SaveSafely() noexcept {
    try {
      Save();
    } catch (...) {
      cerr << "Failed to save database: "
           << GetFullMessage(std::current_exception()) << endl;
    }
  }

private:
  void OnSaveTimer() noexcept {
    SaveSafely();
    ScheduleSave();
  }

  void ScheduleSave() {
    save_timer.Schedule(std::chrono::minutes(1));
  }

  void OnExpireTimer() noexcept {
    clients.Expire(GetEventLoop().SteadyNow() - std::chrono::minutes(10));
    if (!clients.empty())
      ScheduleExpire();
  }

  void ScheduleExpire() {
    expire_timer.Schedule(std::chrono::minutes(5));
  }

  void OnOgnExpireTimer() noexcept {
    ogn_traffic.Expire(GetEventLoop().SteadyNow() - MAX_OGN_TRAFFIC_AGE);
    ScheduleOgnExpire();
  }

  void ScheduleOgnExpire() noexcept {
    ogn_expire_timer.Schedule(std::chrono::minutes(1));
  }

  void PushOgnTraffic(const OGNTrafficEntry &t) noexcept;

  void SendTrafficCallsign(SocketAddress address, uint64_t key,
                           uint32_t pilot_id,
                           const std::string &callsign) noexcept;

  void SendNearTrafficSnapshot(SocketAddress address, uint64_t key,
                               const GeoPoint &location, int altitude,
                               unsigned client_id,
                               const char *reason) noexcept;

  void SendNearTrafficSnapshot(CloudClient &client,
                               const char *reason) noexcept;

  void MaybeSendNearTrafficSnapshot(CloudClient &client,
                                    const char *reason,
                                    bool force = false) noexcept;

  template<typename F>
  void ForEachClientNearTraffic(
    const GeoPoint &target_location, int target_altitude,
    bool target_altitude_valid,
    std::optional<uint64_t> exclude_key, F &&f) noexcept(
    noexcept(f(std::declval<CloudClient &>()))) {
    for (const auto &i : clients.QueryWithinRange(target_location,
                                                  TRAFFIC_RANGE)) {
      if (exclude_key && i->key == *exclude_key)
        continue;

      if (!IsTrafficRelevantToClient(i->location, i->altitude,
                                     target_location, target_altitude,
                                     target_altitude_valid))
        continue;

      f(*i);
    }
  }

  /* OGNAprsHandler */
  void OnAprsLine(std::string_view line) noexcept override;

protected:
  /* virtual methods from class SkyLinesTracking::Server */
  void OnFix(const Client &client,
             const SkyLinesTracking::ReceivedFix &fix) override;

  void LoadOGNDeviceDatabase() noexcept;

  /**
   * Forward the fix to OGN, if the pilot agreed and the aircraft may
   * be tracked.
   */
  void ForwardToOGN(CloudClient &client,
                    const SkyLinesTracking::ReceivedFix &fix) noexcept;

  void OnPing(const Client &client, unsigned id) override;

  void OnTrafficRequest(const Client &client, bool nearby,
                        const ::GeoPoint &location,
                        int altitude, uint32_t cookie) override;

  void OnUserNameRequest(const Client &client,
                         uint32_t user_id) override;

  void OnWaveSubmit(const Client &client,
                    std::chrono::milliseconds time_of_day,
                    const ::GeoPoint &a, const ::GeoPoint &b,
                    int bottom_altitude,
                    int top_altitude,
                    double lift) override;

  void OnThermalSubmit(const Client &client,
                       std::chrono::milliseconds time_of_day,
                       const ::GeoPoint &bottom_location,
                       int bottom_altitude,
                       const ::GeoPoint &top_location,
                       int top_altitude,
                       double lift) override;

  void OnThermalRequest(const Client &client) override;

  void OnSendError(SocketAddress address,
                   std::exception_ptr e) noexcept override {
    cerr << "Failed to send to " << address
         << ": " << GetFullMessage(e)
         << endl;
  }

  void OnError(std::exception_ptr e) override {
    cerr << GetFullMessage(e) << endl;
    GetEventLoop().Break();
  }

#ifndef _WIN32
  void OnQuitSignal() noexcept {
    GetEventLoop().Break();
  }

  void OnReloadSignal() noexcept {
    SaveSafely();
    LoadOGNDeviceDatabase();
  }

  void OnDumpSignal() noexcept {
    DumpClients();
  }
#endif
};

void
CloudServer::OnAprsLine(std::string_view line) noexcept
{
  const OGNAprsParseResult p = ParseOGNAprsLine(line);
  if (!p.valid) {
    if (GetEnvBool("XCS_CLOUD_DEBUG"))
      cerr << "OGN\tignore\t" << line << endl;
    return;
  }

  if (!IsForwardableOgnTraffic(p, line)) {
    if (GetEnvBool("XCS_CLOUD_DEBUG"))
      cerr << "OGN\tground-station\t" << p.station_id << endl;
    return;
  }

  try {
    OGNTrafficEntry &t =
      ogn_traffic.Upsert(p.station_id, p.location, p.altitude,
                         p.altitude_valid,
                         p.track_deg, p.track_valid,
                         p.flarm_id, p.flarm_valid,
                         p.aircraft_type, p.address_type, p.callsign);

    if (GetEnvBool("XCS_CLOUD_DEBUG")) {
      cout << "OGN\ttraffic\t" << p.station_id << '\t'
           << t.location << '\t' << t.altitude << "m\t"
           << "pilot_id=" << t.pilot_id;
      if (p.aircraft_type != 0)
        cout << "\ttype=" << p.aircraft_type;
      if (p.track_valid)
        cout << "\ttrack=" << p.track_deg;
      if (!t.callsign.empty())
        cout << "\tcallsign=" << t.callsign;
      cout << endl;
    }

    PushOgnTraffic(t);
  } catch (...) {
    cerr << "OGN\talloc-error\t" << p.station_id << endl;
  }
}

void
CloudServer::SendTrafficCallsign(SocketAddress address, uint64_t key,
                                 uint32_t pilot_id,
                                 const std::string &callsign) noexcept
{
  if (callsign.empty())
    return;

  SendUserNameResponse(*this, address, key, pilot_id, callsign);

  if (GetEnvBool("XCS_CLOUD_DEBUG"))
    cerr << "USER_NAME\tpush\tpilot_id=" << pilot_id
         << "\tname=" << callsign << endl;
}

void
CloudServer::PushOgnTraffic(const OGNTrafficEntry &t) noexcept
{
  const auto now = std::chrono::steady_clock::now();
  const auto min_stamp = now - MAX_OGN_TRAFFIC_AGE;
  if (t.stamp < min_stamp)
    return;

  ForEachClientNearTraffic(t.location, t.altitude, t.altitude_valid, {},
                           [&](CloudClient &i) {
                             MaybeSendNearTrafficSnapshot(i, "TRAFFIC_OGN");
                           });
}

void
CloudServer::MaybeSendNearTrafficSnapshot(CloudClient &client,
                                          const char *reason,
                                          bool force) noexcept
{
  const auto now = std::chrono::steady_clock::now();
  if (!force && now < client.last_traffic_push + TRAFFIC_PUSH_INTERVAL)
    return;

  client.last_traffic_push = now;
  SendNearTrafficSnapshot(client, reason);
}

void
CloudServer::SendNearTrafficSnapshot(CloudClient &client,
                                       const char *reason) noexcept
{
  SendNearTrafficSnapshot(client.address, client.key, client.location,
                          client.altitude, client.id, reason);
}

void
CloudServer::SendNearTrafficSnapshot(SocketAddress address, uint64_t key,
                                     const GeoPoint &location, int altitude,
                                     unsigned client_id,
                                     const char *reason) noexcept
{
  const auto now = std::chrono::steady_clock::now();
  const auto min_stamp = now - MAX_TRAFFIC_AGE;
  const auto min_ogn_stamp = now - MAX_OGN_TRAFFIC_AGE;

  TrafficResponseSender s(*this, address, key);

  unsigned n = 0;
  unsigned n_cloud = 0;
  unsigned n_ogn = 0;
  for (const auto &traffic : clients.QueryWithinRange(location,
                                                      TRAFFIC_RANGE)) {
    if (traffic->key == key)
      continue;

    if (traffic->stamp < min_stamp)
      continue;

    if (!IsTrafficRelevantToClient(location, altitude,
                                   traffic->location, traffic->altitude,
                                   traffic->altitude >= 0))
      continue;

    if (n >= MAX_TRAFFIC_TARGETS_PER_RESPONSE)
      break;

    s.Add(traffic->id, traffic->time_of_day_ms,
          traffic->location, traffic->altitude,
          TrafficRecordExtensions::FromOgn(traffic->track_deg,
                                           traffic->track_valid,
                                           traffic->aircraft_type,
                                           0, false,
                                           traffic->altitude >= 0));
    ++n_cloud;
    ++n;
  }

  if (n < MAX_TRAFFIC_TARGETS_PER_RESPONSE) {
    const uint32_t time_ms = MsUtcMidnight();
    for (const auto &og :
         ogn_traffic.QueryWithinRange(location, TRAFFIC_RANGE)) {
      if (og->stamp < min_ogn_stamp)
        continue;

      if (!IsForwardableOgnTraffic(*og))
        continue;

      if (!IsTrafficRelevantToClient(location, altitude,
                                     og->location, og->altitude,
                                     og->altitude_valid))
        continue;

      if (n >= MAX_TRAFFIC_TARGETS_PER_RESPONSE)
        break;

      s.Add(og->pilot_id, time_ms, og->location, og->altitude,
            TrafficRecordExtensions::FromOgn(*og));
      SendTrafficCallsign(address, key, og->pilot_id, og->callsign);
      ++n_ogn;
      ++n;
    }
  }

  s.Flush();

  if (n > 0 || std::strcmp(reason, "TRAFFIC_FIX") == 0) {
    cout << reason << '\t' << address << '\t'
         << std::hex << key << std::dec << '\t'
         << client_id << '\t' << location << '\t'
         << "alt=" << altitude << "m\t"
         << "cloud=" << n_cloud << "\togn=" << n_ogn
         << "\ttotal=" << n << endl;
  }
}

void
CloudServer::LoadOGNDeviceDatabase() noexcept
{
  const char *path = GetEnvString("XCS_CLOUD_OGN_DDB", nullptr);
  if (path == nullptr)
    return;

  if (ogn_ddb.LoadFile(Path(path)))
    cout << "OGN\tddb\tblocked=" << ogn_ddb.GetBlockedCount() << endl;
}

void
CloudServer::ForwardToOGN(CloudClient &client,
                          const SkyLinesTracking::ReceivedFix &fix) noexcept
{
  using namespace std::chrono;

  if (ogn_client == nullptr || !ogn_client->CanSend() ||
      !fix.ogn || !fix.ogn->opt_in || !fix.ogn->gps_altitude ||
      !fix.location.IsValid() || !ogn_ddb.IsAllowed(fix.ogn->id))
    return;

  /* one fix every 10 s at most, and never an older one; a much
     smaller time is the next day */
  if (client.ogn_forwarded) {
    const auto last = *client.ogn_forwarded;
    if (fix.time_of_day < last + seconds{10} &&
        fix.time_of_day + hours{12} > last)
      return;
  }

  const std::string line = FormatOGNXCSBeacon({
    fix.ogn->id,
    fix.time_of_day,
    fix.location,
    fix.track_valid ? std::optional<unsigned>{fix.track_deg} : std::nullopt,
    fix.ground_speed,
    *fix.ogn->gps_altitude,
    fix.ogn->vertical_speed,
  });
  if (line.empty() || !ogn_client->SendLine(line))
    return;

  client.ogn_forwarded = fix.time_of_day;
  cout << "OGN_TX\t" << line << endl;
}

void
CloudServer::OnFix(const Client &c,
                   const SkyLinesTracking::ReceivedFix &fix)
{
  const ::GeoPoint &location = fix.location;
  const int altitude = fix.altitude;
  const unsigned track_deg = fix.track_deg;
  const bool track_valid = fix.track_valid;
  const uint32_t time_of_day_ms = fix.time_of_day.count();

  bool use_fix = location.IsValid();
  if (use_fix && IsReorderedFix(clients.Find(c.key), time_of_day_ms)) {
    /* keep the newer position; the client is still alive */
    cout << "OLD_FIX\t" << ToString(c.address) << '\t'
         << std::hex << c.key << std::dec << endl;
    use_fix = false;
  }

  CloudClient *client;
  if (use_fix) {
    bool was_empty = clients.empty();

    client = &clients.Make(c.address, c.key, location, altitude,
                           track_deg, track_valid, time_of_day_ms);

    cout << "FIX\t"
         << client->address << '\t'
         << std::hex << client->key << std::dec << '\t'
         << client->id << '\t'
         << client->location << '\t'
         << client->altitude << 'm';
    if (track_valid)
      cout << "\ttrack=" << track_deg;
    if (fix.ogn && fix.ogn->gps_altitude)
      cout << "\tgps=" << *fix.ogn->gps_altitude << 'm';
    cout << endl;

    if (was_empty)
      ScheduleExpire();
  } else {
    client = clients.Find(c.key);
    if (client != nullptr)
      clients.Refresh(*client, c.address);
  }

  if (client != nullptr && use_fix) {
    client->UpdateFix(fix);
    ForwardToOGN(*client, fix);
  }

  if (client == nullptr || !use_fix)
    return;

  /* Always push a full nearby snapshot to the client that sent the FIX. */
  MaybeSendNearTrafficSnapshot(*client, "TRAFFIC_FIX", true);

  /* Push full snapshots to other nearby clients (same as OGN updates). */
  ForEachClientNearTraffic(location, altitude, altitude >= 0, c.key,
                           [&](CloudClient &i) {
                             MaybeSendNearTrafficSnapshot(i, "TRAFFIC_FIX", true);
                           });
}

void
CloudServer::OnPing(const Client &client, unsigned id)
{
  using namespace std::chrono;
  const auto minute = duration_cast<minutes>(
    system_clock::now().time_since_epoch()).count();
  const uint32_t cookie =
    MakeTrafficCookie(cookie_secret, client.address, client.key, minute);
  SendPacket(client.address,
             SkyLinesTracking::MakeAck(client.key, id, cookie));
}

bool
CloudServer::AllowLocatedReply(SocketAddress address) noexcept
{
  using namespace std::chrono;
  const auto now = steady_clock::now();
  const auto stale_before = now - seconds{60};

  if (located_reply_at.size() >= MAX_LOCATED_REPLY_SLOTS) {
    for (auto i = located_reply_at.begin(); i != located_reply_at.end();) {
      if (i->second < stale_before)
        i = located_reply_at.erase(i);
      else
        ++i;
    }
  }

  const auto key = LocatedReplyKey::From(address);
  const auto it = located_reply_at.find(key);
  if (it != located_reply_at.end()) {
    if (now < it->second + seconds{5})
      return false;

    it->second = now;
    return true;
  }

  if (located_reply_at.size() >= MAX_LOCATED_REPLY_SLOTS)
    return false;

  located_reply_at.emplace(key, now);
  return true;
}

void
CloudServer::OnTrafficRequest(const Client &c, bool nearby,
                             const ::GeoPoint &location, int altitude,
                             uint32_t cookie)
{
  if (!nearby) {
    if (GetEnvBool("XCS_CLOUD_DEBUG"))
      cerr << "TRAFFIC_REQUEST\tignored\tnot-near\t"
           << std::hex << c.key << std::dec << endl;
    return;
  }

  /* the position in the request is where the client wants traffic;
     it is not stored and not forwarded */
  if (location.IsValid()) {
    using namespace std::chrono;
    const auto minute = duration_cast<minutes>(
      system_clock::now().time_since_epoch()).count();
    if (!CheckTrafficCookie(cookie_secret, cookie, c.address, c.key,
                            minute) ||
        !AllowLocatedReply(c.address))
      return;

    SendNearTrafficSnapshot(c.address, c.key, location, altitude,
                            0, "TRAFFIC_REQUEST");
    return;
  }

  auto *client = clients.Find(c.key);
  if (client == nullptr) {
    cerr << "TRAFFIC_REQUEST\trejected\tunknown-client\t"
         << ToString(c.address) << '\t'
         << std::hex << c.key << std::dec << endl;
    return;
  }

  MaybeSendNearTrafficSnapshot(*client, "TRAFFIC_REQUEST", true);
}

void
CloudServer::OnUserNameRequest(const Client &c, uint32_t user_id)
{
  const OGNTrafficEntry *traffic = ogn_traffic.FindByPilotId(user_id);
  if (traffic == nullptr || traffic->callsign.empty())
    return;

  SendTrafficCallsign(c.address, c.key, user_id, traffic->callsign);
}

void
CloudServer::OnWaveSubmit(const Client &c,
                          [[maybe_unused]] std::chrono::milliseconds time_of_day,
                          const ::GeoPoint &a, const ::GeoPoint &b,
                          int bottom_altitude,
                          int top_altitude,
                          double lift)
{
  auto *client = clients.Find(c.key);
  if (client == nullptr)
    /* we don't trust the client if he didn't sent anything to us
       yet */
    return;

  cout << "WAVE\t"
       << client->address << '\t'
       << std::hex << client->key << std::dec << '\t'
       << client->id << '\t'
       << a << '\t'
       << b << '\t'
       << bottom_altitude << '-' << top_altitude << "m\t"
       << lift << "m/s"
       << endl;
}

void
CloudServer::OnThermalSubmit(const Client &c,
                             [[maybe_unused]] std::chrono::milliseconds time_of_day,
                             const ::GeoPoint &bottom_location,
                             int bottom_altitude,
                             const ::GeoPoint &top_location,
                             int top_altitude,
                             double lift)
{
  auto *client = clients.Find(c.key);
  if (client == nullptr)
    /* we don't trust the client if he didn't sent anything to us
       yet */
    return;

  cout << "THERMAL\t"
       << client->address << '\t'
       << std::hex << client->key << std::dec << '\t'
       << client->id << '\t'
       << top_location << '\t'
       << bottom_altitude << '-' << top_altitude << "m\t"
       << lift << "m/s"
       << endl;

  const auto &thermal =
    thermals.Make(c.key,
                  AGeoPoint(bottom_location, bottom_altitude),
                  AGeoPoint(top_location, top_altitude),
                  lift);

  /* send this new thermal to all interested clients immediately */
  const auto now = std::chrono::steady_clock::now();
  for (const auto &i : clients.QueryWithinRange(bottom_location,
                                                THERMAL_RANGE)) {
    if (i->key == c.key)
      /* ignore this client's own submissions - he knows them
         already */
      continue;

    if (now > i->wants_thermals)
      /* not interested (anymore) */
      continue;

    ThermalResponseSender s(*this, i->address, i->key);
    s.Add(thermal.Pack());
    s.Flush();
  }
}

void
CloudServer::OnThermalRequest(const Client &c)
{
  auto *client = clients.Find(c.key);
  if (client == nullptr)
    /* we don't send our data to clients who didn't sent anything to
       us yet */
    return;

  const auto now = std::chrono::steady_clock::now();

  client->wants_thermals = now + REQUEST_EXPIRY;

  const auto min_time = now - MAX_THERMAL_AGE;

  ThermalResponseSender s(*this, c.address, c.key);

  unsigned n = 0;
  for (const auto &thermal : thermals.QueryWithinRange(client->location,
                                                       THERMAL_RANGE)) {
    if (thermal->client_key == c.key)
      /* ignore this client's own submissions - he knows them
         already */
      continue;

    if (thermal->time < min_time)
      /* don't send old thermals, they're useless */
      continue;

    if (n >= 256)
      break;

    s.Add(thermal->Pack());
    ++n;
  }

  s.Flush();

  cout << "THERMAL_REQUEST\t" << client->address << '\t'
       << std::hex << client->key << std::dec << '\t'
       << client->id << '\t' << client->location << '\t'
       << "count=" << n << endl;
}

void
CloudServer::Load()
{
  FileReader fr(db_path);
  Deserialiser s(fr);
  CloudData::Load(s);

  cout << "DB\tloaded\tclients="
       << std::distance(clients.begin(), clients.end())
       << "\tthermals="
       << std::distance(thermals.begin(), thermals.end()) << endl;
}

void
CloudServer::Save()
{
  cout << "Saving data to " << db_path.c_str() << endl;

  FileOutputStream fos(db_path);

  {
    Serialiser s(fos);
    CloudData::Save(s);
    s.Flush();
  }

  fos.Commit();
}

int
main(int argc, char **argv)
try {
  if (argc != 2) {
    cerr << "Usage: " << argv[0] << " DBPATH" << endl;
    cerr << "Optional env: XCS_CLOUD_OGN=1 enables OGN/APRS-IS ingest "
            "(see XCS_CLOUD_OGN_* variables)."
         << endl;
    cerr << "Optional env: XCS_CLOUD_DEBUG=1 enables verbose debug logging."
         << endl;
    return EXIT_FAILURE;
  }

  const Path db_path(argv[1]);

  EventLoop event_loop;
  SignalMonitorInit(event_loop);
  AtScopeExit() { SignalMonitorFinish(); };

  const bool enable_ogn = GetEnvBool("XCS_CLOUD_OGN");

  std::unique_ptr<CloudServer> server;
  const char *bind_mode;
  try {
    server = std::make_unique<CloudServer>(db_path, event_loop,
                                           IPv6Address(CloudServer::GetDefaultPort()),
                                           enable_ogn);
    bind_mode = "ipv6-dual-stack";
  } catch (...) {
    cerr << "IPv6 bind failed, falling back to IPv4" << endl;
    server = std::make_unique<CloudServer>(db_path, event_loop,
                                           IPv4Address(CloudServer::GetDefaultPort()),
                                           enable_ogn);
    bind_mode = "ipv4";
  }

  cout << "START\tport=" << CloudServer::GetDefaultPort()
       << "\tbind=" << bind_mode
       << "\tdb=" << db_path.c_str()
       << "\tdebug=" << (GetEnvBool("XCS_CLOUD_DEBUG") ? "1" : "0") << endl;

  try {
    server->Load();
  } catch (const std::runtime_error &e) {
    cerr << "Failed to load database" << endl;
    PrintException(e);
  }

  event_loop.Run();

  server->Save();

  return EXIT_SUCCESS;
} catch (const std::exception &exception) {
  PrintException(exception);
  return EXIT_FAILURE;
}
