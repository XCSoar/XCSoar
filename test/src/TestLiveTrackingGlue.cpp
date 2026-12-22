// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * Tests for the enable/disable reset in LiveTracking::Glue.  The
 * network Client is replaced by the fakes below, so nothing is sent.
 * The EventLoop runs in this thread, which makes the order of events
 * deterministic.  The real rate limit applies, hence the pauses.
 */

#include "Tracking/Loctome/Glue.hpp"
#include "NMEA/MoreData.hpp"
#include "NMEA/Derived.hpp"
#include "net/State.hpp"
#include "lib/curl/Global.hxx"
#include "event/Loop.hxx"
#include "co/Task.hxx"
#include "TestUtil.hpp"

#include <chrono>
#include <coroutine>
#include <thread>

static unsigned logins, positions;

/** Suspend the next login or position until the test resumes it. */
static bool hold_login, hold_position;
static std::coroutine_handle<> pending;

struct Hold {
  bool hold;

  bool await_ready() const noexcept { return !hold; }
  void await_suspend(std::coroutine_handle<> h) noexcept { pending = h; }
  void await_resume() const noexcept {}

  /* runs after resuming, or when the coroutine is destroyed */
  ~Hold() noexcept { pending = {}; }
};

namespace LiveTracking {

Co::Task<UserID>
Client::GetUserID(const char *, const char *)
{
  ++logins;
  co_await Hold{hold_login};
  co_return UserID(1);
}

Co::Task<void>
Client::SendPosition(const Session &, unsigned, const Fix &,
                     const TrackInfo *)
{
  ++positions;
  co_await Hold{hold_position};
}

Co::Task<void>
Client::EndTracking(const Session &, unsigned, TrackEndStatus)
{
  co_return;
}

} // namespace LiveTracking

NetState
GetNetState() noexcept
{
  return NetState::CONNECTED;
}

static MoreData basic;
static DerivedInfo calculated;

static void
Run(EventLoop &loop)
{
  loop.ResetFinish();
  loop.Finish();
  loop.Run();
}

/** Wait out the rate limit, deliver a new fix and run the task. */
static void
Step(EventLoop &loop, LiveTracking::Glue &glue, bool flying)
{
  std::this_thread::sleep_for(std::chrono::milliseconds(5100));

  ++basic.date_time_utc.second;
  calculated.flight.flying = flying;
  glue.OnTimer(basic, calculated);
  Run(loop);
}

int
main()
{
  plan_tests(9);

  EventLoop loop;
  CurlGlobal curl(loop);
  Loctome::Glue glue(curl);

  basic.date_time_utc = BrokenDateTime(2026, 6, 1, 12, 0, 0);
  basic.time_available.Update(TimeStamp{std::chrono::seconds(1)});
  basic.location_available.Update(TimeStamp{std::chrono::seconds(1)});
  basic.location = GeoPoint(Angle::Degrees(-4), Angle::Degrees(40));
  basic.gps.real = true;

  LiveTracking::Settings enabled;
  enabled.SetDefaults();
  enabled.enabled = true;
  enabled.username = "pilot";
  enabled.password = "secret";
  enabled.interval = 5;
  enabled.ask_status = false;

  auto disabled = enabled;
  disabled.enabled = false;

  /* disable while the login is running */
  glue.SetSettings(enabled);
  hold_login = true;
  Step(loop, glue, true);
  ok1(logins == 1 && pending);

  glue.SetSettings(disabled);
  ok1(!pending); /* the coroutine is gone and cannot complete */

  Step(loop, glue, true);
  ok1(logins == 1 && positions == 0);

  /* had the old login restored the session, this would send a
     position instead of logging in */
  hold_login = false;
  glue.SetSettings(enabled);
  Step(loop, glue, true);
  ok1(logins == 2 && positions == 0);

  /* disable while a position is being sent */
  hold_position = true;
  Step(loop, glue, true);
  ok1(positions == 1 && pending);

  glue.SetSettings(disabled);
  ok1(!pending);

  Step(loop, glue, true);
  ok1(logins == 2 && positions == 1);

  /* re-enable after a recorded landing */
  hold_position = false;
  glue.SetSettings(enabled);
  Step(loop, glue, true);

  calculated.flight.flying = false;
  glue.OnTimer(basic, calculated); /* rate limited: only recorded */
  Run(loop);

  glue.SetSettings(disabled);
  glue.SetSettings(enabled);
  Step(loop, glue, true);
  /* if "landed" were still set, there would be no login */
  ok1(logins == 4);

  Step(loop, glue, true);
  ok1(positions == 2);

  glue.BeginShutdown();

  return exit_status();
}
