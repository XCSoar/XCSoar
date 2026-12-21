// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "util/StaticString.hxx"
#include "Polar/Shape.hpp"

/** Default maximum cruise speed (m/s, ≈270 km/h) for device-provided polars
    when no plane-specific value is known */
static constexpr double DEFAULT_MAX_CRUISE_SPEED = 75.0;

struct Plane
{
  StaticString<32> registration;
  StaticString<6> competition_id;
  StaticString<32> type;

  StaticString<32> polar_name;

  PolarShape polar_shape;

  double empty_mass;
  double dry_mass_obsolete; // unused entry for plane file compatibility. to be removed 2023..
  double max_ballast;

  /** Maximum takeoff weight (kg).  Zero when the plane file has none. */
  double max_takeoff_mass = 0;
  /** Max. Cruise Speed (m/s), see GlidePolar::max_cruise_speed */
  double max_cruise_speed;
  double wing_area;

  /** Time to drain full ballast (s) */
  unsigned dump_time;

  unsigned handicap;

  /**
   * Type of glider from a list, published by WeGlide server to select
   * the correct glider id for the flight to upload.  The list is
   * published on https://raw.githubusercontent.com/ the data of the
   * selected glider you can find on
   * https://api.weglide.org/v1/aircraft/$(ID)
   */
  unsigned weglide_glider_type;

  /**
   * Is a plane profile file active (not the default plane)?
   * This is set when a plane profile file is loaded from Profile::GetPath("PlanePath").
   */
  bool plane_profile_active;

  /** True when MTOW is known and the all-up mass is above it. */
  [[nodiscard]]
  constexpr bool IsOverMaxTakeoffMass(double total_mass) const noexcept {
    return max_takeoff_mass > 0 && total_mass > max_takeoff_mass;
  }
};
