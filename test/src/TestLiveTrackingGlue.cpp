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
#include "Tracking/Loctome/Glue.hpp"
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
static unsigned last_vehicle_type;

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
Client::SendPosition(const Session &, unsigned, const Fix &fix,
                     const TrackInfo *)
{
  ++positions;
  last_vehicle_type = fix.vehicle_type;
  co_await Hold{hold_position};
}

Co::Task<void>
Client::EndTracking(const Session &, unsigned, TrackEndStatus)
{
  ++ends;
  co_return;
}

void
Client::EndTrackingSync(const Session &, unsigned, TrackEndStatus)
{
  ++ends;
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
  plan_tests(33);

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

  /*
   * Loctome Hike And Fly keeps tracking on the ground.
   * The vehicle type changes between ground and airborne.
   */
  Loctome::Glue loctome_glue(curl);

  auto loctome_enabled = enabled;
  loctome_enabled.vehicleType =
    LiveTracking::Settings::VehicleType::HIKE_AND_FLY;
  loctome_enabled.start_distance = 0;

  loctome_glue.SetSettings(loctome_enabled);

  const unsigned loctome_logins = logins;
  const unsigned loctome_positions = positions;
  const unsigned loctome_previous_ends = ends;

  /* Ground: create the session, then send vehicle_type 100. */
  Step(loop, loctome_glue, false);
  ok1(logins == loctome_logins + 1 &&
      positions == loctome_positions);

  Step(loop, loctome_glue, false);
  ok1(logins == loctome_logins + 1 &&
      positions == loctome_positions + 1 &&
      last_vehicle_type == 100);

  /* Airborne: vehicle_type must change to 101. */
  Step(loop, loctome_glue, true);
  ok1(logins == loctome_logins + 1 &&
      positions == loctome_positions + 2 &&
      last_vehicle_type == 101);

  /* Landing: vehicle_type must return to 100 without ending the session. */
  Step(loop, loctome_glue, false);
  ok1(logins == loctome_logins + 1 &&
      positions == loctome_positions + 3 &&
      last_vehicle_type == 100 &&
      ends == loctome_previous_ends);

  /* Changing credentials must close the old session first. */
  auto loctome_updated = loctome_enabled;
  loctome_updated.username = "new-user";
  loctome_updated.password = "new-password";
  loctome_updated.device_id = "new-device";

  const unsigned previous_logins_after_update = logins;
  const unsigned previous_ends_after_update = ends;

  loctome_glue.SetSettings(loctome_updated);

  /* The old session must be ended before applying new credentials. */
  Step(loop, loctome_glue, false);
  ok1(ends == previous_ends_after_update + 1 &&
      logins == previous_logins_after_update);

  /* Apply the pending settings. */
  Step(loop, loctome_glue, false);

  /* The next tracking cycle must log in with the new configuration. */
  Step(loop, loctome_glue, false);
  /* Send the first position in the new session. */
  const unsigned previous_positions_before_disable = positions;
  Step(loop, loctome_glue, false);
  ok1(positions == previous_positions_before_disable + 1 &&
      last_vehicle_type == 100);
  ok1(logins == previous_logins_after_update + 1);

  /* Disable Loctome and close the new session. */
  auto loctome_disabled = loctome_updated;
  loctome_disabled.enabled = false;

  const unsigned previous_ends_before_disable = ends;
  loctome_glue.SetSettings(loctome_disabled);
  Step(loop, loctome_glue, false);
  ok1(ends == previous_ends_before_disable + 1);

  loctome_glue.BeginShutdown();

  /*
   * Hike And Fly starts tracking only after reaching the configured
   * straight-line distance from the first GPS position.
   */
  Loctome::Glue threshold_glue(curl);

  auto threshold_settings = loctome_enabled;
  threshold_settings.start_distance = 50;
  threshold_glue.SetSettings(threshold_settings);

  const unsigned threshold_logins = logins;
  const unsigned threshold_positions = positions;

  /* First GPS fix establishes the origin. */
  basic.location = GeoPoint(Angle::Degrees(-4), Angle::Degrees(40));
  Step(loop, threshold_glue, false);
  ok1(logins == threshold_logins &&
      positions == threshold_positions);

  /* Moving less than 50 metres must not start tracking. */
  basic.location = GeoPoint(Angle::Degrees(-3.9998),
                            Angle::Degrees(40));
  Step(loop, threshold_glue, false);
  ok1(logins == threshold_logins &&
      positions == threshold_positions);

  /* Reaching more than 50 metres starts the session. */
  basic.location = GeoPoint(Angle::Degrees(-3.9993),
                            Angle::Degrees(40));
  Step(loop, threshold_glue, false);
  ok1(logins == threshold_logins + 1 &&
      positions == threshold_positions);

  /* The next cycle sends the first position. */
  Step(loop, threshold_glue, false);
  ok1(positions == threshold_positions + 1 &&
      last_vehicle_type == 100);

  /* Returning to the origin must not stop tracking. */
  basic.location = GeoPoint(Angle::Degrees(-4), Angle::Degrees(40));
  Step(loop, threshold_glue, false);
  ok1(positions == threshold_positions + 2 &&
      last_vehicle_type == 100);

  threshold_glue.BeginShutdown();

  /*
   * Disabling and re-enabling Loctome must capture a new origin.
   */
  Loctome::Glue reset_glue(curl);

  auto reset_settings = threshold_settings;
  reset_glue.SetSettings(reset_settings);

  basic.location = GeoPoint(Angle::Degrees(-4), Angle::Degrees(40));
  Step(loop, reset_glue, false);

  auto reset_disabled = reset_settings;
  reset_disabled.enabled = false;
  reset_glue.SetSettings(reset_disabled);

  reset_glue.SetSettings(reset_settings);

  const unsigned reset_logins = logins;
  const unsigned reset_positions = positions;

  /* The first fix after re-enabling establishes a new origin. */
  basic.location = GeoPoint(Angle::Degrees(-3.998), Angle::Degrees(40));
  Step(loop, reset_glue, false);
  ok1(logins == reset_logins &&
      positions == reset_positions);

  /* Less than 50 metres from the new origin still does not start. */
  basic.location = GeoPoint(Angle::Degrees(-3.9978),
                            Angle::Degrees(40));
  Step(loop, reset_glue, false);
  ok1(logins == reset_logins &&
      positions == reset_positions);

  /* Reaching 50 metres from the new origin starts tracking. */
  basic.location = GeoPoint(Angle::Degrees(-3.9973),
                            Angle::Degrees(40));
  Step(loop, reset_glue, false);
  ok1(logins == reset_logins + 1);

  reset_glue.BeginShutdown();

  /*
   * Application shutdown must end an active Loctome session.
   */
  Loctome::Glue shutdown_glue(curl);

  auto shutdown_settings = loctome_enabled;
  shutdown_settings.start_distance = 0;
  shutdown_glue.SetSettings(shutdown_settings);

  /* Start the session and send at least one position. */
  Step(loop, shutdown_glue, false);
  Step(loop, shutdown_glue, false);

  const unsigned shutdown_previous_ends = ends;

  shutdown_glue.EndTrackingOnShutdown();

  ok1(ends == shutdown_previous_ends + 1);

  shutdown_glue.BeginShutdown();

  return exit_status();
}
