// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * Tests that LiveTracking::Glue preserves an in-flight request and
 * its session when tracking is disabled and re-enabled.
 * The network Client is replaced by the fakes below, so nothing is sent.
 * The EventLoop runs in this thread, which makes the order of events
 * deterministic. The real rate limit applies, hence the pauses.
 */

#include "Tracking/LiveTrack24/Glue.hpp"
#include "NMEA/MoreData.hpp"
#include "NMEA/Derived.hpp"
#include "net/State.hpp"
#include "lib/curl/Global.hxx"
#include "event/Loop.hxx"
#include "co/Task.hxx"
#include "TestUtil.hpp"

#include <cassert>
#include <chrono>
#include <coroutine>
#include <thread>
#include <utility>

static unsigned logins, positions, ends;

/** Suspend the next login or position until the test resumes it. */
static bool hold_login, hold_position;
static std::coroutine_handle<> pending;

struct Hold {
  bool hold;

  bool await_ready() const noexcept { return !hold; }
  void await_suspend(std::coroutine_handle<> h) noexcept {
    assert(!pending);
    pending = h;
  }
  void await_resume() const noexcept {}

  /* Runs after resuming, or when the coroutine is destroyed. */
  ~Hold() noexcept { pending = {}; }
};

static void
ResumePending()
{
  auto h = std::exchange(pending, std::coroutine_handle<>{});
  assert(h);
  h.resume();
}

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
  ++ends;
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
  plan_tests(16);

  EventLoop loop;
  CurlGlobal curl(loop);
  LiveTrack24::Glue glue(curl);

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

  /* Disable while the login is running. */
  glue.SetSettings(enabled);
  hold_login = true;
  Step(loop, glue, true);
  ok1(logins == 1 && pending);

  glue.SetSettings(disabled);
  ok1(pending);

  Step(loop, glue, true);
  ok1(logins == 1 && positions == 0 && pending);

  /* The login completes even while tracking is disabled. */
  hold_login = false;
  ResumePending();
  ok1(!pending && logins == 1);

  Step(loop, glue, true);
  ok1(logins == 1 && positions == 0 && !pending);

  /* Re-enable: the existing session must be reused. */
  glue.SetSettings(enabled);
  hold_position = true;
  Step(loop, glue, true);
  ok1(logins == 1 && positions == 1 && pending);

  /* Disable while a position is being sent. */
  glue.SetSettings(disabled);
  ok1(pending);

  Step(loop, glue, true);
  ok1(logins == 1 && positions == 1 && pending);

  /* The position completes while tracking is disabled. */
  hold_position = false;
  ResumePending();
  ok1(!pending && positions == 1);

  Step(loop, glue, true);
  ok1(logins == 1 && positions == 1 && !pending);

  /* Re-enable and send another position using the retained session. */
  glue.SetSettings(enabled);
  Step(loop, glue, true);
  ok1(logins == 1 && positions == 2 && ends == 0);

  /*
   * Record a landing while rate limited.  The session must be closed
   * before the next flight starts, even across disable/enable.
   */
  calculated.flight.flying = false;
  glue.OnTimer(basic, calculated);
  Run(loop);

  glue.SetSettings(disabled);
  glue.SetSettings(enabled);
  Step(loop, glue, true);
  ok1(logins == 1 && positions == 2 && ends == 1);

  /* The next request starts a new session. */
  Step(loop, glue, true);
  ok1(logins == 2 && positions == 2 && ends == 1);

  Step(loop, glue, true);
  ok1(logins == 2 && positions == 3 && ends == 1);

  glue.BeginShutdown();

  /*
   * A new flight starts after a landing was recorded while tracking
   * was disabled.  With no previous session, tracking must resume
   * immediately instead of waiting for another fix.
   */
  LiveTrack24::Glue glue_without_session(curl);
  glue_without_session.SetSettings(enabled);
  glue_without_session.SetSettings(disabled);

  calculated.flight.flying = false;
  glue_without_session.OnTimer(basic, calculated);

  glue_without_session.SetSettings(enabled);

  const unsigned previous_logins = logins;
  const unsigned previous_positions = positions;
  const unsigned previous_ends = ends;

  Step(loop, glue_without_session, true);
  ok1(logins == previous_logins + 1 &&
      positions == previous_positions &&
      ends == previous_ends);

  Step(loop, glue_without_session, true);
  ok1(logins == previous_logins + 1 &&
      positions == previous_positions + 1 &&
      ends == previous_ends);

  glue_without_session.BeginShutdown();

  return exit_status();
}
