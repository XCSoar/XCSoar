// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Geo/GeoPoint.hpp"
#include "co/Task.hxx"

#include <chrono>
#include <stdexcept>
#include <string>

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

  /**
   * Heading over ground [degrees].  Only meaningful when
   * #heading_available is true; a value of 0 is a valid northbound
   * heading, not "unknown".
   */
  unsigned heading = 0;

  /** Whether #heading is valid. */
  bool heading_available = false;

  bool flying = false;
};

/**
 * Serialise one position report to the JSON body of the FFVL v2
 * "PositionPush" schema.  The "heading" field is omitted when
 * Fix::heading_available is false (the schema defines 0 as North).
 */
std::string
SerializePosition(const Fix &fix);

/**
 * POSTs one position to the FFVL (VLSafe) tracking API v2
 * ("/trackers").  Throws on any error, including a non-200 HTTP
 * status.
 */
Co::Task<void>
PushPosition(CurlGlobal &curl, const char *tracker_key, const Fix &fix);

} // namespace FFVL
