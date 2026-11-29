// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Glue.hpp"
#include "Settings.hpp"
#include "Tracking/CloudSettings.hpp"
#include "Queue.hpp"
#include "Assemble.hpp"
#include "NMEA/MoreData.hpp"
#include "NMEA/Derived.hpp"
#include "net/State.hpp"
#include "io/async/GlobalAsioThread.hpp"
#include "util/ByteOrder.hxx"
#include "util/Compiler.h"
#include "util/EnvParser.hpp"
#include "util/StringCompare.hxx"
#include "LogFile.hpp"
#include "Interface.hpp"
#include "MapWindow/GlueMapWindow.hpp"
#include "UIGlobals.hpp"

#include <cassert>

using namespace std::chrono;

static constexpr auto CLOUD_INTERVAL = minutes(1);

/**
 * A fix the XCSoar Cloud forwards to OGN goes every 10 s, the rate
 * documented for OGNXCS in glidernet/ogn-aprs-protocol.
 */
static constexpr auto CLOUD_OGN_INTERVAL = seconds(10);
static constexpr auto RECONNECT_INTERVAL = seconds(30);

SkyLinesTracking::Glue::Glue(EventLoop &event_loop,
                             Handler *_handler)
  :client(event_loop, _handler, TrafficSource::SKYLINES),
   cloud_client(event_loop, _handler, TrafficSource::CLOUD)
{
}

SkyLinesTracking::Glue::~Glue()
{
  BeginShutdown();
}

void
SkyLinesTracking::Glue::ClearCloudCookie() noexcept
{
  cloud_cookie = 0;
  cloud_cookie_refresh_at = {};
}

void
SkyLinesTracking::Glue::SetCloudCookie(uint32_t flags) noexcept
{
  if (flags == 0)
    return;

  cloud_cookie = flags;
  cloud_cookie_refresh_at = steady_clock::now() + seconds{50};
}

void
SkyLinesTracking::Glue::BeginShutdown() noexcept
{
  client.Close();
  cloud_client.Close();
  ClearCloudCookie();
  delete queue;
  queue = nullptr;
}

inline bool
SkyLinesTracking::Glue::IsNetConnected(bool roaming_allowed) const
{
  switch (GetNetState()) {
  case NetState::UNKNOWN:
    /* we don't know if we have an internet connection - be
       optimistic, and assume everything's ok */
    return true;

  case NetState::DISCONNECTED:
    return false;

  case NetState::CONNECTED:
    return true;

  case NetState::ROAMING:
    return roaming_allowed;
  }

  assert(false);
  gcc_unreachable();
}

inline void
SkyLinesTracking::Glue::SendFixes(const NMEAInfo &basic)
{
  assert(client.IsConnected());

  if (!basic.time_available) {
    clock.Reset();
    return;
  }

  if (!IsNetConnected(skylines_roaming)) {
    if (clock.CheckAdvance(basic.time, interval)) {
      /* queue the packet, send it later */
      if (queue == nullptr)
        queue = new Queue();
      queue->Push(ToFix(client.GetKey(), basic));
    }

    return;
  }

  if (queue != nullptr) {
    /* send queued fix packets, 8 at a time */
    unsigned n = 8;
    while (n-- > 0) {
      const auto &packet = queue->Peek();
      client.SendPacket(packet);

      queue->Pop();
      if (queue->IsEmpty()) {
        delete queue;
        queue = nullptr;
        break;
      }
    }

    return;
  } else if (clock.CheckAdvance(basic.time, interval))
    client.SendFix(basic);
}

void
SkyLinesTracking::Glue::SendCloudFix(const MoreData &basic,
                                     const DerivedInfo &calculated)
{
  assert(cloud_client.IsConnected());

  if (!basic.time_available) {
    cloud_clock.Reset();
    return;
  }

  if (!basic.location_available)
    return;

  if (!calculated.flight.flying)
    return;

  /* a simulator or replay position is not a track */
  if (!basic.gps.real && !GetEnvBool("XCS_CLOUD_DEBUG"))
    return;

  if (!IsNetConnected(cloud_roaming)) {
    if (GetEnvBool("XCS_CLOUD_DEBUG"))
      LogFmt("Cloud: FIX skipped (network/roaming gate)");
    return;
  }

  /* the radio address only goes with the pilot's consent, and only if
     the FLARM allows tracking */
  const auto &hardware = basic.flarm.hardware;
  const uint32_t ogn_id = cloud_forward_to_ogn &&
    hardware.privacy_known && !hardware.privacy &&
    hardware.no_tracking_known && !hardware.no_tracking
    ? MakeOGNId(hardware)
    : 0;

  const FloatDuration interval = ogn_id != 0
    ? FloatDuration{CLOUD_OGN_INTERVAL}
    : FloatDuration{CLOUD_INTERVAL};
  if (cloud_clock.CheckAdvance(basic.time, interval)) {
    cloud_client.SendPacket(ToOGNFix(cloud_client.GetKey(), basic,
                                     ogn_id, ogn_id != 0));
    if (GetEnvBool("XCS_CLOUD_DEBUG"))
      LogFmt("Cloud: sent FIX flying={}", calculated.flight.flying);
  }

  if (last_climb_time > basic.time)
    /* recover from time warp */
    last_climb_time = TimeStamp::Undefined();

  constexpr FloatDuration min_climb_duration = seconds{30};
  constexpr double min_height_gain = 100;
  if (!calculated.circling &&
      calculated.climb_start_time.IsDefined() &&
      calculated.climb_start_time > last_climb_time &&
      calculated.cruise_start_time > calculated.climb_start_time + min_climb_duration &&
      calculated.cruise_start_altitude > calculated.climb_start_altitude + min_height_gain &&
      calculated.cruise_start_altitude_te > calculated.climb_start_altitude_te + min_height_gain) {
    /* we just stopped circling - send our thermal location to the
       XCSoar Cloud server */
    // TODO: use TE altitude?
    last_climb_time = calculated.cruise_start_time;

    const auto duration = calculated.cruise_start_time - calculated.climb_start_time;
    double height_gain = calculated.cruise_start_altitude - calculated.climb_start_altitude;
    double lift = height_gain / duration.count();

    cloud_client.SendThermal(ToBE32(basic.time.Cast<::duration<uint32_t, milliseconds::period>>().count()),
                             calculated.climb_start_location,
                             iround(calculated.climb_start_altitude),
                             calculated.cruise_start_location,
                             iround(calculated.cruise_start_altitude),
                             (double)lift);
  }
}

void
SkyLinesTracking::Glue::Tick(const MoreData &basic,
                             const DerivedInfo &calculated)
{
  const bool simulator =
    basic.location_available && !basic.gps.real;
  const bool cloud_debug = GetEnvBool("XCS_CLOUD_DEBUG");

  if (simulator && !cloud_debug) {
    /* no track from the simulator or from replay; traffic still */
    if (cloud_show_traffic) {
      ReconnectCloud();
      if (cloud_client.IsConnected())
        SendCloudTrafficRequest(basic);
    }
    return;
  }

  ReconnectClients();

  if (client.IsConnected() && !simulator) {
    SendFixes(basic);

    if (traffic_enabled &&
        traffic_clock.CheckAdvance(basic.clock, minutes(1)))
      client.SendTrafficRequest(true, true, near_traffic_enabled);
  }

  if (cloud_client.IsConnected()) {
    SendCloudFix(basic, calculated);
    SendCloudTrafficRequest(basic);

    if (thermal_enabled &&
        thermal_clock.CheckAdvance(basic.clock, minutes(1)))
      cloud_client.SendThermalRequest();
  }
}

static int
CloudRequestAltitude(const MoreData &basic) noexcept
{
  if (basic.baro_altitude_available)
    return int(basic.baro_altitude);

  if (basic.gps_altitude_available)
    return int(basic.gps_altitude);

  return -1;
}

/** Map centre while the map is showing, otherwise the aircraft. */
static ::GeoPoint
CloudRequestLocation(const MoreData &basic) noexcept
{
  if (CommonInterface::main_window != nullptr) {
    if (const GlueMapWindow *map = UIGlobals::GetMapIfActive();
        map != nullptr) {
      const auto &projection = map->VisibleProjection();
      if (projection.IsValid())
        return projection.GetGeoScreenCenter();
    }
  }

  if (basic.location_available)
    return basic.location;

  return GeoPoint::Invalid();
}

void
SkyLinesTracking::Glue::SendCloudTrafficRequest(const MoreData &basic)
{
  if (!cloud_show_traffic)
    return;

  const ::GeoPoint location = CloudRequestLocation(basic);
  if (!location.IsValid())
    return;

  const auto now = steady_clock::now();
  if (cloud_cookie == 0 || now >= cloud_cookie_refresh_at) {
    /* the snapshot waits until the ACK comes back */
    if (cloud_client.IsConnected() && now >= cloud_ping_at) {
      cloud_client.SendPing(cloud_ping_id++);
      cloud_ping_at = now + seconds{5};
    }
    return;
  }

  if (!cloud_traffic_clock.CheckAdvance(basic.clock, seconds(5)))
    return;

  cloud_client.SendTrafficRequest(false, false, true, location,
                                  CloudRequestAltitude(basic),
                                  cloud_cookie);
  if (GetEnvBool("XCS_CLOUD_DEBUG"))
    LogFmt("Cloud: sent TRAFFIC_REQUEST (near)");
}

void
SkyLinesTracking::Glue::ReconnectCloud()
{
  const auto now = steady_clock::now();
  if (cloud_client.IsEnabled() && !cloud_client.IsDefined() &&
      !cloud_host.empty() && IsNetConnected(cloud_roaming) &&
      now >= cloud_retry_at) {
    cloud_retry_at = now + RECONNECT_INTERVAL;
    ClearCloudCookie();
    cloud_client.Open(*global_cares_channel, cloud_host.c_str(), cloud_port);
  }
}

void
SkyLinesTracking::Glue::ReconnectClients()
{
  const auto now = steady_clock::now();
  if (client.IsEnabled() && !client.IsDefined() &&
      IsNetConnected(skylines_roaming) && now >= client_retry_at) {
    client_retry_at = now + RECONNECT_INTERVAL;
    client.Open(*global_cares_channel, "tracking.skylines.aero");
  }

  ReconnectCloud();
}

void
SkyLinesTracking::Glue::SetSettings(const Settings &skylines_settings,
                                    const CloudSettings &cloud_settings)
{
  thermal_enabled = cloud_settings.show_thermals;
  cloud_show_traffic = cloud_settings.show_traffic;
  cloud_roaming = cloud_settings.roaming;
  cloud_forward_to_ogn = cloud_settings.forward_to_ogn;

  if (cloud_settings.enabled == TriState::TRUE && cloud_settings.key != 0) {
    cloud_client.SetKey(cloud_settings.key);

    const char *host = cloud_settings.HostCStr();
    const unsigned port = cloud_settings.EffectivePort();
    const bool endpoint_changed =
      !StringIsEqual(cloud_host, host) || cloud_port != port;
    if (endpoint_changed && cloud_client.IsDefined()) {
      cloud_client.Close();
      ClearCloudCookie();
    }

    cloud_host = host;
    cloud_port = port;

    /* Do not start DNS while offline (LiveTrack24 / TIM do the same).
       ProcessTimer re-applies settings often; Open() without this gate
       retries resolve on every failure and floods xcsoar.log (#1750).
       ReconnectClients() retries later when connectivity returns. */
    if (!cloud_client.IsDefined() && IsNetConnected(cloud_roaming)) {
      cloud_retry_at = steady_clock::now() + RECONNECT_INTERVAL;
      ClearCloudCookie();
      cloud_client.Open(*global_cares_channel, host, port);
      if (GetEnvBool("XCS_CLOUD_DEBUG"))
        LogFmt("Cloud: opening {}:{} (simulator override enabled)",
               host, port);
    }
  } else {
    cloud_client.Close();
    ClearCloudCookie();
    cloud_client.SetKey(0);
    cloud_retry_at = {};
    cloud_host.clear();
    cloud_port = 0;
  }

  if (!skylines_settings.enabled || skylines_settings.key == 0) {
    delete queue;
    queue = nullptr;
    client.Close();
    client.SetKey(0);
    client_retry_at = {};
    return;
  }

  client.SetKey(skylines_settings.key);

  interval = seconds(skylines_settings.interval);

  traffic_enabled = skylines_settings.traffic_enabled;
  near_traffic_enabled = skylines_settings.near_traffic_enabled;

  skylines_roaming = skylines_settings.roaming;

  if (!client.IsDefined() && IsNetConnected(skylines_roaming)) {
    client_retry_at = steady_clock::now() + RECONNECT_INTERVAL;
    client.Open(*global_cares_channel, "tracking.skylines.aero");
  }
}
