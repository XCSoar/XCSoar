// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Glue.hpp"
#include "NMEA/MoreData.hpp"
#include "NMEA/Derived.hpp"
#include "Units/System.hpp"
#include "Operation/Operation.hpp"
#include "LogFile.hpp"
#include "Version.hpp"
#include "co/Task.hxx"
#include "lib/curl/Global.hxx"
#include "net/State.hpp"
#include "util/Exception.hxx"
#include "util/Macros.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>

namespace LiveTracking {

/**
 * Sent until the profile has a device id of its own (see
 * Profile::Init*DeviceID()); the protocol only needs a string that is
 * not "0".
 */
static constexpr const char *FALLBACK_DEVICE_ID = "xcsoar";

/**
 * The servers ask for at least this much time between two requests
 * that carry one fix each; LiveTrack24 blocks a pilot who sends more
 * than 60 requests per minute.
 */
static constexpr std::chrono::seconds MIN_INTERVAL{5};

/** How long the server blocks a pilot who sent too many requests. */
static constexpr std::chrono::minutes RATE_LIMIT_PAUSE{20};

/** Maximum attempts to end a session after settings have changed. */
static constexpr unsigned FORCED_END_MAX_ATTEMPTS = 3;

/**
 * How long Tick() waits for the pilot's answer of the end-of-flight
 * status dialog before it closes the session with "Everything OK".
 */
static constexpr std::chrono::minutes STATUS_ANSWER_TIMEOUT{10};

static VehicleType
MapVehicleType(Settings::VehicleType vt)
{
  static constexpr VehicleType vehicleTypeMap[] = {
    VehicleType::GLIDER,
    VehicleType::PARAGLIDER,
    VehicleType::POWERED_AIRCRAFT,
    VehicleType::HOT_AIR_BALLOON,
    VehicleType::FLEX_WING_FAI1,
    VehicleType::RIGID_WING_FAI5,
  };

  static_assert(ARRAY_SIZE(vehicleTypeMap) + 1 ==
                unsigned(Settings::VehicleType::COUNT));

  const unsigned vti = unsigned(vt);
  if (vti >= ARRAY_SIZE(vehicleTypeMap))
    return VehicleType::GLIDER;

  return vehicleTypeMap[vti];
}

Glue::Glue(CurlGlobal &curl, const Service &_service) noexcept
  :service(_service),
   client(curl, service,
          AppInfo{service.app_key, XCSoar_Version, FALLBACK_DEVICE_ID}),
   task(curl.GetEventLoop())
{
  settings.SetDefaults();
}

void
Glue::EndTrackingOnShutdown() noexcept
{
  task.Cancel();

  if (!session.IsDefined())
    return;

  if (packet_id <= 1) {
    session = {};
    return;
  }

  session.privacy = unsigned(settings.privacy);
  const TrackEndStatus status =
    settings.ask_status && settings.status_serial != status_serial_seen
    ? settings.status
    : TrackEndStatus::EVERYTHING_OK;

  try {
    client.EndTrackingSync(session, packet_id, status);
    session = {};
  } catch (...) {
    LogError(std::current_exception(), "Loctome shutdown track_end error");
  }
}

void
Glue::BeginShutdown() noexcept
{
  task.BeginShutdown();
}

void
Glue::SetSettings(const Settings &_settings)
{
  const bool was_hike_and_fly =
    service.keep_tracking_on_ground &&
    settings.enabled &&
    settings.vehicleType == Settings::VehicleType::HIKE_AND_FLY;

  const bool is_hike_and_fly =
    service.keep_tracking_on_ground &&
    _settings.enabled &&
    _settings.vehicleType == Settings::VehicleType::HIKE_AND_FLY;

  if (!was_hike_and_fly || !is_hike_and_fly) {
    start_location.reset();
    start_distance_reached = false;
  }

  if (pending_settings) {
    pending_settings = _settings;
    return;
  }

  const bool credentials_changed =
    _settings.username != settings.username ||
    _settings.password != settings.password ||
    _settings.device_id != settings.device_id;

  if (service.keep_tracking_on_ground &&
      (credentials_changed || (!_settings.enabled && settings.enabled))) {
    pending_settings = _settings;
    return;
  }

  if (credentials_changed) {
    /* wait for the current job to finish */
    task.Cancel();

    /* a cancelled request may have reached the server already */
    PostponeNextRequest(std::chrono::steady_clock::now() + MIN_INTERVAL);

    /* now it's safe to access these variables */
    session = {};
    waiting_status = false;
    landed.store(false);

    device_id = _settings.device_id;
    client.SetDeviceID(device_id.empty()
                       ? std::string_view{FALLBACK_DEVICE_ID}
                       : std::string_view{device_id.c_str()});
  }

  settings = _settings;
}

void
Glue::OnTimer(const MoreData &basic, const DerivedInfo &calculated)
{
  if (task.IsShuttingDown())
    return;

  if (pending_settings) {
    const auto &new_settings = *pending_settings;

    if (service.keep_tracking_on_ground &&
        new_settings.enabled &&
        new_settings.vehicleType == Settings::VehicleType::HIKE_AND_FLY &&
        new_settings.start_distance > 0 &&
        !start_location &&
        basic.time_available &&
        basic.gps.real &&
        basic.location_available)
      start_location = basic.location;

    if (task.IsRunning()) {
      return;
    }

    if (!session.IsDefined()) {
      const bool credentials_changed =
        pending_settings->username != settings.username ||
        pending_settings->password != settings.password ||
        pending_settings->device_id != settings.device_id;

      settings = std::move(*pending_settings);
      pending_settings.reset();

      if (credentials_changed) {
        device_id = settings.device_id;
        client.SetDeviceID(device_id.empty()
                           ? std::string_view{FALLBACK_DEVICE_ID}
                           : std::string_view{device_id.c_str()});
      }

      waiting_status = false;
      landed.store(false);
    } else {
      if (std::chrono::steady_clock::now() < next_request.load())
        return;

      if (GetNetState() == NetState::DISCONNECTED)
        return;

      task.Start(Tick(settings, true), BIND_THIS_METHOD(OnCompletion));
      return;
    }
  }

  if (!calculated.flight.flying)
    /* remember a landing even while tracking is disabled */
    landed.store(true);

  if (!settings.enabled)
    /* disabled by configuration */
    /* note that we are allowed to read "settings" without locking the
       mutex, because the background thread never writes to this
       attribute */
    return;

  if (!basic.time_available || !basic.gps.real || !basic.location_available)
    /* can't track without a valid GPS fix */
    return;

  if (service.keep_tracking_on_ground &&
      settings.vehicleType == Settings::VehicleType::HIKE_AND_FLY &&
      settings.start_distance > 0) {
    if (!start_distance_reached) {
      if (!start_location) {
        start_location = basic.location;
        return;
      }

      if (start_location->Distance(basic.location) <
          settings.start_distance)
        return;

      start_distance_reached = true;
    }
  }

  if (settings.username.empty() || settings.password.empty())
    /* the server only takes tracks of a logged-in pilot */
    return;

  if (std::chrono::steady_clock::now() < next_request.load())
    /* the server measures the time between two requests as they
       arrive, so a slow request must not shorten the gap; after the
       rate limit, a request would only extend the server's block */
    return;

  if (GetNetState() == NetState::DISCONNECTED)
    /* no link; do not start HTTP to the server (see SkyLines Glue) */
    return;

  if (!clock.CheckUpdate(std::max(std::chrono::seconds(settings.interval),
                                  MIN_INTERVAL)))
    /* later */
    return;

  if (task.IsRunning())
    /* still running, skip this submission */
    return;

  date_time = basic.date_time_utc;
  if (!date_time.IsDatePlausible())
    /* use "today" if the GPS didn't provide a date */
    (BrokenDate &)date_time = BrokenDate::TodayUTC();

  if (session.IsDefined() && date_time.ToTimePoint() == last_timestamp)
    /* the GPS has not delivered a new fix since the last packet */
    return;

  location = basic.location;
  horizontal_accuracy = basic.gps.horizontal_accuracy;
  altitude = basic.NavAltitudeAvailable()
    ? (int)std::lround(basic.nav_altitude)
    : 0;
  ground_speed = basic.ground_speed_available
    ? (unsigned)std::lround(Units::ToUserUnit(basic.ground_speed,
                                              Unit::KILOMETER_PER_HOUR))
    : 0u;
  course = basic.track_available
    ? (unsigned)std::lround(basic.track.AsBearing().Degrees()) % 360
    : 0u;

  /* a landing that has not been handled yet ends the session first */
  airborne = calculated.flight.flying;

  const bool keep_tracking =
    service.keep_tracking_on_ground &&
    settings.vehicleType == Settings::VehicleType::HIKE_AND_FLY;

  flying = keep_tracking || (airborne && !landed.load());

  task.Start(Tick(settings), BIND_THIS_METHOD(OnCompletion));
}

Co::InvokeTask
Glue::Tick(Settings settings, bool force_end)
{
  if (std::chrono::steady_clock::now() < next_request.load())
    /* OnTimer() may have seen the previous task finish before
       OnCompletion() stored the new time */
    co_return;

  if (force_end) {
    if (session.IsDefined()) {
      if (packet_id > 1) {
        /* Keep the old session until trackEnd succeeds or retries
           are exhausted. */
        session.privacy = unsigned(settings.privacy);
        const TrackEndStatus status =
          settings.ask_status &&
          settings.status_serial != status_serial_seen
          ? settings.status
          : TrackEndStatus::EVERYTHING_OK;

        try {
          co_await client.EndTracking(session, packet_id, status);
        } catch (const ServerError &) {
          /* The server rejected the old session: do not retry it. */
          session = {};
          forced_end_attempts = 0;
          throw;
        } catch (...) {
          ++forced_end_attempts;

          if (forced_end_attempts >= FORCED_END_MAX_ATTEMPTS) {
            session = {};
            forced_end_attempts = 0;
          }

          throw;
        }
      }

      session = {};
      forced_end_attempts = 0;
    }

    waiting_status = false;
    landed.store(false);
    co_return;
  }

  assert(settings.enabled);

  /* A new flight may start before a session exists.  In that case
     there is no previous track to end, so resume tracking now. */
  if (!flying && airborne && !session.IsDefined()) {
    landed.store(false);
    flying = true;
  }

  if (!flying) {
    if (session.IsDefined()) {
      if (settings.ask_status && !waiting_status) {
        /* Give the pilot a chance to say how the flight ended: the
           LANDING event shows the dialog, whose answer arrives in
           Settings::status_serial/status.  Keep the session until
           then (or the timeout below), so the status can still be
           sent with trackEnd. */
        waiting_status = true;
        status_wait_since = std::chrono::steady_clock::now();
        last_timestamp = {};
        co_return;
      }

      if (waiting_status && !airborne &&
          std::chrono::steady_clock::now() - status_wait_since <
            STATUS_ANSWER_TIMEOUT &&
          settings.status_serial == status_serial_seen)
        /* still no answer: keep waiting */
        co_return;

      /* The answer (if any) decides the status; without one, report
         "Everything OK", as the LiveTracker24 trackers do. */
      const TrackEndStatus status =
        settings.ask_status && settings.status_serial != status_serial_seen
        ? settings.status
        : TrackEndStatus::EVERYTHING_OK;
      waiting_status = false;

      /* Keep the session until trackEnd succeeds, so a failure is
         retried.  Drop the fix time so that retry is not skipped.
         landed stays set, so a takeoff cannot resume this session. */
      session.privacy = unsigned(settings.privacy);
      last_timestamp = {};
      try {
        co_await client.EndTracking(session, packet_id, status);
      } catch (...) {
        if (airborne) {
          /* the next flight has started and this end failed */
          session = {};
          landed.store(false);
        }
        throw;
      }
      session = {};
    }

    waiting_status = false;
    landed.store(false);
    /* don't track if not flying */
    co_return;
  }

  /* remember the dialog answers that existed before this flight; a
     new answer can only be this flight's landing dialog */
  status_serial_seen = settings.status_serial;

  const auto current_timestamp = date_time.ToTimePoint();

  if (session.IsDefined() &&
      current_timestamp + std::chrono::minutes(1) < last_timestamp) {
    /* Close this session, then log in on the next tick.  On failure
       drop it too: resuming it can stall the rest of the flight,
       because a later fix error does not clear packet id > 1. */
    session.privacy = unsigned(settings.privacy);
    try {
      co_await client.EndTracking(session, packet_id,
                                  TrackEndStatus::EVERYTHING_OK);
    } catch (...) {
      session = {};
      throw;
    }
    session = {};

    /* that was this interval's request; log in with the next one */
    co_return;
  }

  last_timestamp = current_timestamp;

  if (!session.IsDefined()) {
    Session new_session;
    new_session.user = co_await client.GetUserID(settings.username,
                                                 settings.password);
    new_session.username = settings.username;
    new_session.id = GenerateSessionID();
    new_session.token = MakeToken(settings.password.c_str(),
                                  new_session.id, service.app_secret);
    last_sent_location.reset();
    last_sent_vehicle_type.reset();
    last_sent_privacy.reset();
    session = std::move(new_session);
    packet_id = 1;
    forced_end_attempts = 0;

    /* the login was this interval's request; the first fix follows
       with the next one */
    co_return;
  }

  /* every request carries the privacy, so a change made during the
     flight goes out with the next fix */
  session.privacy = unsigned(settings.privacy);

  const unsigned vehicle_type =
    settings.vehicleType == Settings::VehicleType::HIKE_AND_FLY
      ? (airborne ? 101u : 100u)
      : unsigned(MapVehicleType(settings.vehicleType));

  const bool filter_ground_hike_and_fly =
    service.keep_tracking_on_ground &&
    settings.vehicleType == Settings::VehicleType::HIKE_AND_FLY &&
    !airborne;

  const unsigned privacy = unsigned(settings.privacy);

  const bool vehicle_type_changed =
    !last_sent_vehicle_type ||
    *last_sent_vehicle_type != vehicle_type;

  const bool privacy_changed =
    !last_sent_privacy ||
    *last_sent_privacy != privacy;

  if (filter_ground_hike_and_fly &&
      !vehicle_type_changed &&
      !privacy_changed &&
      last_sent_location &&
      std::isfinite(horizontal_accuracy) &&
      horizontal_accuracy >= 0 &&
      last_sent_location->Distance(location) < 2 * horizontal_accuracy)
    co_return;

  const Fix fix{
    current_timestamp,
    location,
    altitude,
    ground_speed,
    course,
    vehicle_type,
  };

  /* advance before the request: a request that fails may still have
     reached the server, and a packet number must not repeat */
  const unsigned id = packet_id++;

  if (id == 1) {
    /* only the first packet describes the track */
    const auto category =
      settings.vehicleType == Settings::VehicleType::HIKE_AND_FLY
        ? VehicleType::GLIDER
        : MapVehicleType(settings.vehicleType);

    const TrackInfo info{
      category,
      settings.vehicle_name.c_str(),
      "XCSoar",
    };

    try {
      co_await client.SendPosition(session, id, fix, &info);
    } catch (...) {
      /* start over, so the next attempt sends the track info again */
      session = {};
      throw;
    }
  } else
    co_await client.SendPosition(session, id, fix, nullptr);

  last_sent_location = location;
  last_sent_vehicle_type = vehicle_type;
  last_sent_privacy = privacy;
}

void
Glue::OnCompletion(std::exception_ptr error) noexcept
{
  auto next = std::chrono::steady_clock::now() + MIN_INTERVAL;

  if (error) {
    try {
      const auto message = fmt::format("{} error", service.name);
      LogError(error, message.c_str());
    } catch (...) {
      LogError(error, "LiveTracking error");
    }

    if (FindNested<RateLimitError>(error) != nullptr)
      next = std::chrono::steady_clock::now() + RATE_LIMIT_PAUSE;
  }

  PostponeNextRequest(next);
}

void
Glue::PostponeNextRequest(std::chrono::steady_clock::time_point t) noexcept
{
  /* only postpone, so a task that Tick() ended early cannot shorten
     a pause; OnCompletion() and SetSettings() may run at the same
     time, because Cancel() does not wait for a completion callback
     that is already running, so keep the later time in either order */
  auto current = next_request.load();
  while (t > current && !next_request.compare_exchange_weak(current, t)) {
  }
}

} // namespace LiveTracking
