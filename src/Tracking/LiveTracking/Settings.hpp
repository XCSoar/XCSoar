// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Protocol.hpp"
#include "util/StaticString.hxx"

#include <cstdint>

namespace LiveTracking {

inline constexpr unsigned START_DISTANCE_MIN = 10;
inline constexpr unsigned START_DISTANCE_MAX = 1000;
inline constexpr unsigned START_DISTANCE_DEFAULT = 50;

struct Settings {
  enum class VehicleType : uint8_t {
    GLIDER = 0,
    PARAGLIDER = 1,
    POWERED_AIRCRAFT = 2,
    HOT_AIR_BALLOON = 3,
    HANGGLIDER_FLEX = 4,
    HANGGLIDER_RIGID = 5,
    HIKE_AND_FLY = 6,
    COUNT = 7,
  };

  /** Who may see the track; the values are the protocol's. */
  enum class Privacy : uint8_t {
    PUBLIC = 0,
    PRIVATE = 1,
    FRIENDS = 2,
    COUNT = 3,
  };

  bool enabled;
  StaticString<64> username;
  StaticString<64> password;

  /**
   * Tracking interval in seconds.
   */
  unsigned interval;

  VehicleType vehicleType;
  /**
   * Minimum straight-line distance in meters before starting
   * Hike and Fly tracking.
   */
  unsigned start_distance;

  StaticString<64> vehicle_name;

  Privacy privacy;

  /**
   * Ask the pilot after landing how the flight ended, and report the
   * answer as the trackEnd status.  When disabled, "Everything OK"
   * is reported without asking (as the LiveTracker24 hardware
   * trackers do when the pilot ignores their end-of-track question).
   */
  bool ask_status;

  /** The answer of the landing dialog, sent as the trackEnd status. */
  TrackEndStatus status;

  /**
   * Incremented by the landing dialog with each answer; the glue
   * compares it against the value it saw while flying to tell a new
   * answer from the previous one.  Not saved to the profile.
   */
  unsigned status_serial;

  /**
   * Random, generated once per installation, see
   * Profile::InitLiveTrack24DeviceID() or
   * Profile::InitLoctomeDeviceID()
   */
  StaticString<20> device_id;

  void SetDefaults() {
    enabled = false;
    username.clear();
    password.clear();

    interval = 60;

    vehicleType = VehicleType::GLIDER;
    start_distance = START_DISTANCE_DEFAULT;
    vehicle_name.clear();

    privacy = Privacy::PUBLIC;

    ask_status = true;
    status = TrackEndStatus::EVERYTHING_OK;
    status_serial = 0;

    device_id.clear();
  }
};

} /* namespace LiveTracking */
