// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * Exercise the PureTrack scheduling policy with an offline client fake.
 * No HTTP client or live backend is linked into this test.
 */

#include "Tracking/PureTrack/Glue.hpp"
#include "NMEA/Derived.hpp"
#include "NMEA/MoreData.hpp"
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

static unsigned inserts, completions;
static bool hold_insert;
static std::coroutine_handle<> pending;

struct Hold {
  bool hold;

  bool await_ready() const noexcept { return !hold; }
  void await_suspend(std::coroutine_handle<> h) noexcept {
    assert(!pending);
    pending = h;
  }
  void await_resume() noexcept {}

  ~Hold() { pending = {}; }
};

static void
ResumePending()
{
  auto h = std::exchange(pending, {});
  assert(h);
  h.resume();
}

namespace PureTrack {

Co::Task<void>
Client::Insert(const Settings &, const Sample &)
{
  (void)curl;
  ++inserts;
  co_await Hold{hold_insert};
  ++completions;
}

} // namespace PureTrack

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

static void
Timer(PureTrack::Glue &glue, EventLoop &loop)
{
  glue.OnTimer(basic, calculated);
  Run(loop);
}

int
main()
{
  plan_tests(8);

  EventLoop loop;
  CurlGlobal curl(loop);
  PureTrack::Glue glue(curl);

  basic.date_time_utc = BrokenDateTime(2026, 6, 1, 12, 0, 0);
  basic.time_available.Update(TimeStamp{std::chrono::seconds(1)});
  basic.location_available.Update(TimeStamp{std::chrono::seconds(1)});
  basic.location = GeoPoint(Angle::Degrees(-4), Angle::Degrees(40));
  basic.gps.real = true;

  PureTrack::Settings enabled;
  enabled.SetDefaults();
  enabled.enabled = true;
  enabled.device_id = "offline-test";
  enabled.interval = 1;

  auto disabled = enabled;
  disabled.enabled = false;

  glue.SetSettings(enabled);

  /* Start an insert and keep it pending. */
  hold_insert = true;
  Timer(glue, loop);
  ok1(inserts == 1 && pending && completions == 0);

  /* A running insert must neither start another one nor consume the
     next interval.  The next timer after completion verifies the clock. */
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  Timer(glue, loop);
  ok1(inserts == 1 && pending && completions == 0);

  hold_insert = false;
  ResumePending();
  Run(loop);
  ok1(!pending && completions == 1);

  /* Completion permits a later submission. */
  hold_insert = true;
  Timer(glue, loop);
  ok1(inserts == 2 && pending && completions == 1);

  /* Disabling cancels the pending insert. */
  glue.SetSettings(disabled);
  ok1(!pending && completions == 1);

  Timer(glue, loop);
  ok1(inserts == 2 && !pending && completions == 1);

  /* Re-enabling permits a later submission after the interval. */
  hold_insert = false;
  glue.SetSettings(enabled);
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  Timer(glue, loop);
  ok1(inserts == 3 && !pending && completions == 2);

  /* Cancellation also covers a submission which is still queued. */
  hold_insert = true;
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  glue.OnTimer(basic, calculated);
  glue.SetSettings(disabled);
  Run(loop);
  ok1(inserts == 3 && !pending && completions == 2);

  glue.BeginShutdown();
  return exit_status();
}
