// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Features.hpp"
#include "FLARM/Id.hpp"

#include <exception>

#include <cstdint>
struct GeoPoint;
struct AGeoPoint;

namespace SkyLinesTracking {

enum class TrafficSource {
  SKYLINES,
  CLOUD,
  COUNT,
};

class Handler {
public:
  /**
   * Called as soon as the UDP socket has been created and is
   * available for I/O.  This does not imply that the SkyLines
   * server is really available.
   */
  virtual void OnSkyLinesReady() {}

  virtual void OnAck([[maybe_unused]] unsigned id,
                     [[maybe_unused]] uint32_t flags) {}
  virtual void OnTraffic([[maybe_unused]] uint32_t pilot_id,
                         [[maybe_unused]] unsigned time_of_day_ms,
                         [[maybe_unused]] const ::GeoPoint &location,
                         [[maybe_unused]] int altitude,
                         [[maybe_unused]] bool altitude_valid,
                         [[maybe_unused]] TrafficSource source,
                         [[maybe_unused]] unsigned track_deg,
                         [[maybe_unused]] bool track_valid,
                         [[maybe_unused]] FlarmId flarm_id,
                         [[maybe_unused]] unsigned aircraft_type) {}
  virtual void OnUserName([[maybe_unused]] uint32_t user_id, [[maybe_unused]] const char *name) {}
  virtual void OnWave([[maybe_unused]] unsigned time_of_day_ms,
                      [[maybe_unused]] const ::GeoPoint &a,
                      [[maybe_unused]] const ::GeoPoint &b,
                      [[maybe_unused]] TrafficSource source) {}
  virtual void OnThermal([[maybe_unused]] unsigned time_of_day_ms,
                         [[maybe_unused]] const AGeoPoint &bottom,
                         [[maybe_unused]] const AGeoPoint &top,
                         [[maybe_unused]] double lift,
                         [[maybe_unused]] TrafficSource source) {}

  /**
   * An error has occurred, and the SkyLines tracking client is
   * defunct.  To make restore its function, call Client::Open()
   * again.
   */
  virtual void OnSkyLinesError(std::exception_ptr e) = 0;
};

} /* namespace SkyLinesTracking */
