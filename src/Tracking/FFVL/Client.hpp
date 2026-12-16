// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Geo/GeoPoint.hpp"
#include "co/Task.hxx"

#include <chrono>
#include <stdexcept>

class CurlGlobal;

namespace FFVL {

/** The server rejected a request because of its rate limit (HTTP 429). */
class RateLimitError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

/** One position report to be sent to the FFVL API. */
struct Fix {
  /** Unix UTC time stamp. */
  std::chrono::system_clock::time_point timestamp{};

  GeoPoint location = GeoPoint::Zero();

  /** Altitude above MSL [m]; negative if unavailable. */
  int altitude = -1;

  /** Heading over ground [degrees]; 0 if unavailable. */
  unsigned heading = 0;

  bool flying = false;
};

/**
 * POSTs one position to the FFVL (VLSafe) tracking API v2
 * ("/trackers").  Throws on any error, including a non-200 HTTP
 * status.
 */
Co::Task<void>
PushPosition(CurlGlobal &curl, const char *tracker_key, const Fix &fix);

} // namespace FFVL
