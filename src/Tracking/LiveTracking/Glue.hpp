// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Settings.hpp"
#include "Client.hpp"
#include "time/PeriodClock.hpp"
#include "Geo/GeoPoint.hpp"
#include "net/AsyncTask.hpp"
#include "time/BrokenDateTime.hpp"

#include <atomic>
#include <chrono>
#include <optional>

struct MoreData;
struct DerivedInfo;
class CurlGlobal;

namespace LiveTracking {

/**
 * The session logic that all #Service instances share: when to log
 * in, send a fix or end the track, the rate limit, the end-of-flight
 * status dialog and the device id.  A service only has to provide its
 * #Service (see LiveTrack24::Glue and Loctome::Glue).
 */
class Glue {
  const Service &service;

  PeriodClock clock;

  Settings settings;

  /** First valid GPS position after enabling Hike And Fly tracking. */
  std::optional<GeoPoint> start_location;

  /** Latched once the configured start distance has been reached. */
  bool start_distance_reached = false;

  /**
   * Settings waiting for the current tracking session to end.
   * Used by services which keep tracking sessions open on the ground.
   */
  std::optional<Settings> pending_settings;

  /**
   * The device id the #Client points to.  Unlike #settings, it is
   * only written after the task has been cancelled.
   */
  decltype(Settings::device_id) device_id;

  /** The current tracking session; may remain open on the ground. */
  Session session;
  unsigned packet_id;

  /** Number of failed forced track_end attempts for the current session. */
  unsigned forced_end_attempts = 0;

  Client client;

  /**
   * The Unix UTC time stamp that was last submitted to the tracking
   * server.  This attribute is used to detect time warps.
   */
  std::chrono::system_clock::time_point last_timestamp{};

  BrokenDateTime date_time;
  GeoPoint location;
  double horizontal_accuracy = -1;

  /** Last position successfully sent to the tracking server. */
  std::optional<GeoPoint> last_sent_location;
  std::optional<unsigned> last_sent_vehicle_type;
  std::optional<unsigned> last_sent_privacy;
  int altitude;
  unsigned ground_speed;
  unsigned course;
  bool flying = false;

  /** What the flight computer said, before #landed forces an end. */
  bool airborne = false;

  /**
   * Was the aircraft on the ground since Tick() last handled a
   * landing?  OnTimer() sets it also while requests are paused, so a
   * landing during a pause still ends the session before the next
   * flight is sent.  Cleared by Tick() after trackEnd succeeds, when
   * a new flight starts without a previous session, or when ending
   * the previous session fails after the next flight has started.
   */
  std::atomic<bool> landed{false};

  /**
   * True while waiting for the answer of the end-of-flight status
   * dialog (Settings::ask_status).  The session is kept open until
   * the pilot answers, the next flight starts or the wait times out;
   * then trackEnd closes it with the answer, or with "Everything OK"
   * if there was none.  Only accessed by Tick() and SetSettings().
   */
  bool waiting_status = false;

  /**
   * The Settings::status_serial value observed while flying and when
   * the wait began; the wait ends when the dialog increments it.
   */
  unsigned status_serial_seen = 0;

  /** When Tick() began waiting for the dialog's answer. */
  std::chrono::steady_clock::time_point status_wait_since{};

  /**
   * No request before this time: #MIN_INTERVAL after the previous
   * request ended, or longer after the server's rate limit.  Written
   * by OnCompletion() in the I/O thread and by SetSettings() after
   * cancelling the task, possibly at the same time (see
   * PostponeNextRequest()); read by OnTimer().
   */
  std::atomic<std::chrono::steady_clock::time_point> next_request{};

  Net::AsyncTask task;

public:
  Glue(CurlGlobal &curl, const Service &_service) noexcept;

  void EndTrackingOnShutdown() noexcept;
  void BeginShutdown() noexcept;

  void SetSettings(const Settings &_settings);
  void OnTimer(const MoreData &basic, const DerivedInfo &calculated);

protected:
  Co::InvokeTask Tick(Settings settings, bool force_end = false);
  void OnCompletion(std::exception_ptr error) noexcept;

private:
  /**
   * Move #next_request to @p t, unless it is already later.
   */
  void PostponeNextRequest(std::chrono::steady_clock::time_point t) noexcept;
};

} // namespace LiveTracking
