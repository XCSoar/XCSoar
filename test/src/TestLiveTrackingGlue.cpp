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
#include "Tracking/LiveTracking/Client.hpp"

#include <cassert>
#include <chrono>
#include <coroutine>
#include <thread>
#include <utility>
#include <stdexcept>
#include <string>

static bool hold_login, hold_position, hold_end;
static bool fail_end;
static bool reject_end;
static std::string last_username, last_password;
static unsigned logins, positions, ends;
static unsigned last_vehicle_type;
static unsigned last_privacy;
static std::coroutine_handle<> pending;

/** Suspend the next login or position until the test resumes it. */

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
Client::GetUserID(const char *username, const char *password)
{
  ++logins;
  last_username = username;
  last_password = password;
  co_await Hold{hold_login};
  co_return UserID(1);
}

Co::Task<void>
Client::SendPosition(const Session &session, unsigned, const Fix &fix,
                     const TrackInfo *)
{
  ++positions;
  last_vehicle_type = fix.vehicle_type;
  last_privacy = session.privacy;
  co_await Hold{hold_position};
}

Co::Task<void>
Client::EndTracking(const Session &, unsigned, TrackEndStatus)
{
  ++ends;
  co_await Hold{hold_end};

  if (reject_end)
    throw ServerError("Simulated terminal track_end rejection");

  if (fail_end)
    throw MalformedReplyError("Simulated malformed track_end reply");
}

void
Client::EndTrackingSync(const Session &, unsigned, TrackEndStatus)
{
  ++ends;

  if (reject_end)
    throw ServerError("Simulated terminal track_end rejection");

  if (fail_end)
    throw std::runtime_error("Simulated track_end failure");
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

  basic.date_time_utc = basic.date_time_utc + std::chrono::seconds(1);
  calculated.flight.flying = flying;
  glue.OnTimer(basic, calculated);
  Run(loop);
}

int
main()
{
  plan_tests(53);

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

  /*
   * On the ground, ignore GPS drift below twice the horizontal accuracy.
   */
  basic.gps.horizontal_accuracy = 10;

  const unsigned positions_before_filter = positions;

  /* Small GPS drift below the threshold must be filtered. */
  basic.location = GeoPoint(Angle::Degrees(-3.99999),
                            Angle::Degrees(40));
  Step(loop, loctome_glue, false);
  ok1(positions == positions_before_filter);

  /* Movement beyond twice the accuracy must be sent. */
  basic.location = GeoPoint(Angle::Degrees(-3.9997),
                            Angle::Degrees(40));
  Step(loop, loctome_glue, false);
  ok1(positions == positions_before_filter + 1);

  /* The filter must be bypassed while airborne. */
  basic.location = GeoPoint(Angle::Degrees(-3.99969),
                            Angle::Degrees(40));
  Step(loop, loctome_glue, true);
  ok1(positions == positions_before_filter + 2 &&
      last_vehicle_type == 101);

  /* Landing must send vehicle_type 100 despite the distance filter. */
  basic.location = GeoPoint(Angle::Degrees(-3.99968),
                            Angle::Degrees(40));
  Step(loop, loctome_glue, false);
  ok1(positions == positions_before_filter + 3 &&
      last_vehicle_type == 100);

  /* Subsequent stationary ground positions must be filtered again. */
  Step(loop, loctome_glue, false);
  ok1(positions == positions_before_filter + 3);

  /* A privacy change must bypass the distance filter. */
  auto loctome_private = loctome_enabled;
  loctome_private.privacy =
    LiveTracking::Settings::Privacy::PRIVATE;
  loctome_glue.SetSettings(loctome_private);

  Step(loop, loctome_glue, false);
  ok1(positions == positions_before_filter + 4 &&
      last_privacy == 1);

  /* Once privacy has been delivered, stationary positions are filtered. */
  Step(loop, loctome_glue, false);
  ok1(positions == positions_before_filter + 4);

  /* Unknown horizontal accuracy must preserve the previous behaviour. */
  basic.gps.horizontal_accuracy = -1;
  Step(loop, loctome_glue, false);
  ok1(positions == positions_before_filter + 5);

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

  /*
   * A transient track_end failure must retain the session and retry.
   */
  auto recovered_settings = loctome_updated;
  recovered_settings.username = "recovered-user";
  recovered_settings.password = "recovered-password";

  const unsigned recovery_logins = logins;
  const unsigned recovery_ends = ends;

  fail_end = true;
  loctome_glue.SetSettings(recovered_settings);
  Step(loop, loctome_glue, false);

  ok1(ends == recovery_ends + 1 &&
      logins == recovery_logins);

  fail_end = false;
  Step(loop, loctome_glue, false);

  ok1(ends == recovery_ends + 2 &&
      logins == recovery_logins);

  /* Apply the corrected settings and start a new login. */
  Step(loop, loctome_glue, false);
  Step(loop, loctome_glue, false);

  ok1(logins == recovery_logins + 1 &&
      last_username == "recovered-user" &&
      last_password == "recovered-password");

  /*
   * Three consecutive failures must exhaust the forced-end retries.
   */
  Step(loop, loctome_glue, false);

  auto final_settings = recovered_settings;
  final_settings.username = "final-user";
  final_settings.password = "final-password";

  const unsigned final_logins = logins;
  const unsigned final_ends = ends;

  fail_end = true;
  loctome_glue.SetSettings(final_settings);

  Step(loop, loctome_glue, false);
  Step(loop, loctome_glue, false);
  Step(loop, loctome_glue, false);

  ok1(ends == final_ends + 3 &&
      logins == final_logins);

  fail_end = false;

  /* The exhausted session must not block corrected credentials. */
  Step(loop, loctome_glue, false);
  Step(loop, loctome_glue, false);

  ok1(logins == final_logins + 1 &&
      last_username == "final-user" &&
      last_password == "final-password");

  /*
   * A terminal server rejection must discard the old session
   * immediately, allowing corrected credentials to be applied.
   */
  auto terminal_settings = final_settings;
  terminal_settings.username = "terminal-user";
  terminal_settings.password = "terminal-password";

  const unsigned terminal_logins = logins;
  const unsigned terminal_ends = ends;

  reject_end = true;
  loctome_glue.SetSettings(terminal_settings);
  Step(loop, loctome_glue, false);

  ok1(ends == terminal_ends + 1 &&
      logins == terminal_logins);

  reject_end = false;

  /* Apply the new settings and start a new session. */
  Step(loop, loctome_glue, false);
  Step(loop, loctome_glue, false);

  ok1(logins == terminal_logins + 1 &&
      last_username == "terminal-user" &&
      last_password == "terminal-password");

  /* Disable Loctome and close the new session. */
  auto loctome_disabled = recovered_settings;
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
   * The first fix during a pending termination must establish
   * the new Hike And Fly origin.
   */
  Loctome::Glue pending_origin_glue(curl);

  auto pending_origin_settings = threshold_settings;
  pending_origin_glue.SetSettings(pending_origin_settings);

  /* Establish an initial origin and start a session. */
  basic.location = GeoPoint(Angle::Degrees(-4), Angle::Degrees(40));
  Step(loop, pending_origin_glue, false);

  basic.location = GeoPoint(Angle::Degrees(-3.9993),
                            Angle::Degrees(40));
  Step(loop, pending_origin_glue, false);
  Step(loop, pending_origin_glue, false);

  /* Disable and re-enable while the old session is active. */
  auto pending_origin_disabled = pending_origin_settings;
  pending_origin_disabled.enabled = false;

  pending_origin_glue.SetSettings(pending_origin_disabled);
  pending_origin_glue.SetSettings(pending_origin_settings);

  hold_end = true;

  const unsigned pending_origin_logins = logins;
  const unsigned pending_origin_positions = positions;

  /* Start termination and leave EndTracking suspended. */
  Step(loop, pending_origin_glue, false);
  ok1(pending && logins == pending_origin_logins);

  /*
   * This fix must become the new origin even though termination
   * is still running. It must not be sent.
   */
  basic.location = GeoPoint(Angle::Degrees(-3.997),
                            Angle::Degrees(40));
  Step(loop, pending_origin_glue, false);

  ok1(logins == pending_origin_logins &&
      positions == pending_origin_positions);

  hold_end = false;
  ResumePending();
  Run(loop);

  /*
   * Apply the pending settings. The current fix at -3.997 is
   * about 196 m from the captured origin at -3.9993 and must
   * start tracking.
   */
  Step(loop, pending_origin_glue, false);

  ok1(logins == pending_origin_logins + 1 &&
      positions == pending_origin_positions);

  /*
   * Tracking has started. The next fix must be sent.
   */
  basic.location = GeoPoint(Angle::Degrees(-3.9969),
                            Angle::Degrees(40));
  Step(loop, pending_origin_glue, false);

  ok1(logins == pending_origin_logins + 1 &&
      positions == pending_origin_positions + 1);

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

  /* A synchronous track_end failure must preserve the session. */
  fail_end = true;
  shutdown_glue.EndTrackingOnShutdown();

  ok1(ends == shutdown_previous_ends + 1);

  /* A subsequent attempt must retry the same session. */
  fail_end = false;
  shutdown_glue.EndTrackingOnShutdown();

  ok1(ends == shutdown_previous_ends + 2);

  shutdown_glue.BeginShutdown();

  return exit_status();
}
