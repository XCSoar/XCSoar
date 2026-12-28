// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "CoInstance.hpp"
#include "Tracking/LiveTracking/Client.hpp"
#include "Tracking/Loctome/Protocol.hpp"
#include "net/http/Init.hpp"
#include "time/BrokenDateTime.hpp"
#include "Units/System.hpp"
#include "system/Args.hpp"
#include "system/StandardVersion.hpp"
#include "ProductName.hpp"
#include "DebugReplay.hpp"
#include "Version.hpp"
#include "co/Task.hxx"
#include "util/PrintException.hxx"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

using namespace Loctome;

/** Canonical name for --version. */
static constexpr const char canonical_name[] = "RunLoctome";

static void
PrintStandardHelp() noexcept
{
  std::printf(
      "Usage: %s [DRIVER] FILE USERNAME PASSWORD\n"
      "\n"
      "Replay an IGC/NMEA file and send positions to Loctome.\n"
      "Sends at most 12 fixes, at intervals of at least 5 seconds.\n"
      "Tracks are sent as private during development.\n"
      "\n"
      "Options:\n"
      "  -h, --help     display this help and exit\n"
      "  --version      output version information and exit\n"
      "\n"
      "Report bugs to: <%s>\n"
      "%s home page: <%s>\n",
      canonical_name, PRODUCT_BUGS_URL, PRODUCT_NAME, PRODUCT_WEB_SITE_URL);
}

/* Loctome takes at most one fix every 5 seconds, and a test
   should not send a whole flight */
static constexpr std::chrono::seconds SEND_INTERVAL{5};
static constexpr unsigned MAX_FIXES = 12;

struct Instance : CoInstance {
  const Net::ScopeInit net_init{GetEventLoop()};
};

static Co::InvokeTask
TestTracking(int argc, char *argv[], LiveTracking::Client &client)
{
  Args args(argc, argv, "[DRIVER] FILE USERNAME PASSWORD");
  DebugReplay *replay = CreateDebugReplay(args);
  if (replay == NULL)
    throw std::runtime_error("CreateDebugReplay() failed");

  const std::string username = args.ExpectNextT();
  const std::string password = args.ExpectNextT();
  args.ExpectEnd();


	Session session;
	const auto &service = GetService();
	session.user = co_await client.GetUserID(username.c_str(),
                                         password.c_str());
	session.username = username;


  session.id = GenerateSessionID();
  session.token = MakeToken(password, session.id, service.app_secret);

  /* Loctome asks for private tracks during development */
  session.privacy = 1;
  printf("User id %u, session id %u\n", session.user, session.id);

  const TrackInfo info{VehicleType::GLIDER, "Hornet", "XCSoar"};

  const BrokenDate now = BrokenDate::TodayUTC();
  TimeStamp first_time = TimeStamp::Undefined();
  BrokenDateTime start_datetime;

  printf("Sending positions ");
  unsigned packet_id = 1;
  TimeStamp last_time = TimeStamp::Undefined();
  while (packet_id <= MAX_FIXES && replay->Next()) {
    const MoreData &basic = replay->Basic();
    if (!basic.time_available || !basic.location_available)
      continue;

    if (last_time.IsDefined() && basic.time < last_time + SEND_INTERVAL)
      continue;

    if (last_time.IsDefined())
      std::this_thread::sleep_for(SEND_INTERVAL);
    last_time = basic.time;

    putchar('.');
    fflush(stdout);

    if (!first_time.IsDefined()) {
      first_time = basic.time;
      start_datetime = BrokenDateTime(now, basic.date_time_utc);
    }

    const auto elapsed =
      std::chrono::duration_cast<std::chrono::system_clock::duration>(
        basic.time - first_time);
    const BrokenDateTime datetime = start_datetime + elapsed;

    const Fix fix{
      datetime.ToTimePoint(), basic.location,
      basic.NavAltitudeAvailable()
        ? (int)std::lround(basic.nav_altitude)
        : 0,
      (unsigned)std::lround(Units::ToUserUnit(basic.ground_speed,
                                              Unit::KILOMETER_PER_HOUR)),
      (unsigned)std::lround(basic.track.AsBearing().Degrees()) % 360,
      unsigned(info.category),
    };

    co_await client.SendPosition(session, packet_id, fix,
                                 packet_id == 1 ? &info : nullptr);
    packet_id++;
  }
  printf("done\n");

  printf("Stopping tracking ... ");
  co_await client.EndTracking(session, packet_id,
                              TrackEndStatus::EVERYTHING_OK);
  printf("done\n");
}

int
main(int argc, char *argv[])
try {
  /* Information options must exit with success and must not run the
     tool's main job.  Handle them before CreateDebugReplay, which
     would otherwise treat the option as a driver name. */
  if (argc >= 2) {
    if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
      PrintStandardHelp();
      return EXIT_SUCCESS;
    }
    if (strcmp(argv[1], "--version") == 0) {
      PrintStandardVersion(canonical_name, XCSoar_Version);
      return EXIT_SUCCESS;
    }
  }

  Instance instance;

  const auto &service = GetService();

  LiveTracking::Client client{
    *Net::curl,
    service,
    LiveTracking::AppInfo{
      service.app_key,
      XCSoar_Version,
      "xcsoar"
    }
  };


  instance.Run(TestTracking(argc, argv, client));
  return EXIT_SUCCESS;
} catch (...) {
  PrintException(std::current_exception());
  return EXIT_FAILURE;
}
