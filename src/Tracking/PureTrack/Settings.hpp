// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "util/StaticString.hxx"

#include <cstdint>

namespace PureTrack {

struct Settings {
  enum class VehicleType : uint8_t {
    GLIDER,
    PARAGLIDER,
    POWERED_AIRCRAFT,
    HOT_AIR_BALLOON,
    HANGGLIDER_FLEX,
    HANGGLIDER_RIGID,
    /* Append values to keep existing profile values stable. */
    TOW,
    HELICOPTER,
    PARACHUTE,
    DROP_PLANE,
    JET,
    UFO,
    AIRSHIP,
    DRONE,
    GYROCOPTER,
    PARAMOTOR,
    CROPDUSTER,
    ROCKET,
    SEA_PLANE,
    AMPHIBIAN,
    TILTROTOR,
    JET_SUPER,
    JET_HEAVY,
    JET_MEDIUM,
    JET_LIGHT,
    TURBOPROP_HEAVY,
    TURBOPROP_MEDIUM,
    TURBOPROP_LIGHT,
    PLANE_TWIN_ENGINE,
    PARAGLIDER_HIKER,
    COUNT,
  };

  bool enabled;

  /**
   * Insert API endpoint URL.
   */
  StaticString<128> endpoint;

  /**
   * Tracking interval in seconds.
   */
  unsigned interval;

  StaticString<64> device_id;
  StaticString<64> label;
  StaticString<32> rego;

  VehicleType vehicle_type;

  static constexpr unsigned DEFAULT_INTERVAL = 60;
  static constexpr const char *DEFAULT_ENDPOINT =
    "https://puretrack.io/api/insert";

  void SetDefaults() {
    enabled = false;
    endpoint = DEFAULT_ENDPOINT;
    interval = DEFAULT_INTERVAL;
    device_id.clear();
    label.clear();
    rego.clear();
    vehicle_type = VehicleType::GLIDER;
  }
};

} // namespace PureTrack
