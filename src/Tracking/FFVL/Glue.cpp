// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Glue.hpp"
#include "AppKey.hpp"
#include "co/Task.hxx"
#include "NMEA/MoreData.hpp"
#include "NMEA/Derived.hpp"
#include "lib/curl/Global.hxx"
#include "net/State.hpp"
#include "time/BrokenDateTime.hpp"
#include "LogFile.hpp"
#include "util/BindMethod.hxx"
#include "util/EnvParser.hpp"
#include "util/Exception.hxx"

#include <chrono>
#include <cmath>

namespace FFVL {

/**
 * The FFVL server rate-limits to 60 requests per minute per IP; ask
 * for at least this much time between two positions.
 */
static constexpr std::chrono::seconds MIN_INTERVAL{5};

/** How long to pause after the server reports a rate limit (429). */
static constexpr std::chrono::minutes RATE_LIMIT_PAUSE{5};

Glue::Glue(CurlGlobal &_curl) noexcept
  :curl(_curl), task(_curl.GetEventLoop())
{
  settings.SetDefaults();
}

void
Glue::BeginShutdown() noexcept
{
  task.BeginShutdown();
}

void
Glue::SetSettings(const Settings &_settings)
{
  if (_settings.tracker_key != settings.tracker_key)
    /* wait for the current job to finish before changing the key */
    task.Cancel();

  settings = _settings;
}

void
Glue::OnTimer(const MoreData &basic, const DerivedInfo &calculated)
{
  if (task.IsShuttingDown())
    return;

  if (!settings.enabled)
    /* disabled by configuration */
    /* note that we are allowed to read "settings" without locking the
       mutex, because the background thread never writes to this
       attribute */
    return;

  if (settings.tracker_key.empty())
    /* the server identifies the pilot by this key */
    return;

  if (GetAppKey().empty())
    /* no API key yet — see AppKey.cpp; nothing is uploaded */
    return;

  if (GetNetState() == NetState::DISCONNECTED)
    /* no link; do not start HTTP to the FFVL server */
    return;

  /* a simulator or replay position is not a track, unless debugging */
  if ((!basic.gps.real && !GetEnvBool("XCS_FFVL_DEBUG")) ||
      !basic.location_available)
    /* can't track without a valid fix from a real GPS */
    return;

  if (!calculated.flight.flying)
    /* only track while flying */
    return;

  if (std::chrono::steady_clock::now() < next_request.load())
    /* after a rate-limit pause, a request would only extend it */
    return;

  if (!clock.CheckUpdate(std::max(std::chrono::seconds(settings.interval),
                                  MIN_INTERVAL)))
    /* later */
    return;

  if (task.IsRunning())
    /* still running, skip this submission */
    return;

  if (basic.time_available && basic.date_time_utc.IsPlausible())
    fix.timestamp = basic.date_time_utc.ToTimePoint();
  else
    /* use the system clock if the GPS didn't provide a time */
    fix.timestamp = std::chrono::system_clock::now();

  fix.location = basic.location;
  fix.altitude = basic.NavAltitudeAvailable()
    ? (int)std::lround(basic.nav_altitude)
    : -1;
  fix.heading = basic.track_available
    ? (unsigned)std::lround(basic.track.AsBearing().Degrees()) % 360
    : 0u;
  fix.flying = calculated.flight.flying;

  task.Start(Tick(settings), BIND_THIS_METHOD(OnCompletion));
}

Co::InvokeTask
Glue::Tick(Settings settings)
{
  co_await PushPosition(curl, settings.tracker_key.c_str(), fix);
}

void
Glue::OnCompletion(std::exception_ptr error) noexcept
{
  auto next = std::chrono::steady_clock::now() + MIN_INTERVAL;

  if (error) {
    LogError(error, "FFVL error");

    if (FindNested<RateLimitError>(error) != nullptr)
      next = std::chrono::steady_clock::now() + RATE_LIMIT_PAUSE;
  }

  /* only postpone, so a task that Tick() ended early cannot shorten
     a pause */
  auto current = next_request.load();
  while (next > current &&
         !next_request.compare_exchange_weak(current, next)) {
  }
}

} // namespace FFVL
