// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Geo/Gravity.hpp"
#include "MapSettings.hpp"

#include <cmath>

/** Manual zoom switches scales only at phase boundaries. */
constexpr bool
ShouldSwitchZoom(CirclingZoomMode mode, bool circling, bool follow) noexcept
{
  if (follow)
    return circling && mode == CirclingZoomMode::AUTOMATIC;

  return mode != CirclingZoomMode::OFF;
}

/** Restart the pinch dead zone when the flight phase changes. */
struct PinchZoom {
  double start_distance = 0;
  double start_scale = 0;
  bool active = false;
  bool changed = false;

  bool RecordChange(double scale, double next) noexcept {
    // Ignore round-off when the projection is already at a zoom limit.
    if (std::abs(next - scale) <= scale * 1e-9)
      return false;

    changed = true;
    return true;
  }

  void Restart(double distance, double scale) noexcept {
    *this = {distance, scale};
  }

  /**
   * Require a noticeable change in finger separation before the map
   * is rescaled.  Fingers always wobble while panning, and rescaling
   * invalidates the cached terrain and topography rendering, which is
   * far more expensive than panning.
   *
   * @return true if the map shall be rescaled; false inside the dead
   * zone and for the event that leaves it, which only sets the new
   * reference
   */
  bool Update(double distance, double scale) noexcept {
    if (active)
      return true;

    const double ratio = distance / start_distance;
    if (ratio > 1.1 || ratio < 0.9) {
      // Rebase without jumping when the fingers cross the dead zone.
      active = true;
      start_distance = distance;
      start_scale = scale;
    }

    return false;
  }
};

/**
 * Clamp a continuous user map scale (keyboard, mouse wheel, pinch,
 * Lua) to the same min/max used by InputEvents::sub_SetZoom().
 *
 * The closest view is about 100 m across the short edge.  Manual zoom
 * is not held out at the cruise distance.
 */
[[nodiscard]] [[gnu::pure]]
double
ClampUserMapScale(double scale) noexcept;

/**
 * Map scale for one phase of flight, in #WindowProjection::GetMapScale()
 * units.  The short edge is eight times this value.
 *
 * Straight flight shows two minutes at @p speed.  A climb shows four
 * diameters of the turn being flown, plus how far the wind carries
 * that circle during half a turn (a full turn over-zooms in strong
 * wind).  @p turn_rate is radians per second.
 * With no turn rate, the circle is minimum speed at 30 degrees of bank.
 *
 * @param speed  airspeed, or minimum speed when the turn is not known (m/s)
 * @param wind  wind speed (m/s), ignored when not circling
 * @return 0 when @p speed is not positive
 */
[[nodiscard]] [[gnu::pure]]
constexpr double
PhaseMapScale(double speed, bool circling,
              double turn_rate = 0, double wind = 0) noexcept
{
  if (!(speed > 0))
    return 0;

  double distance_m;
  if (circling) {
    /* Below the circling detector's 4°/s, there is no measured turn. */
    constexpr double min_turn_rate = 4. * 0.01745329251994;
    constexpr double tan_bank_30 = 0.57735026919;
    constexpr double pi = 3.141592653589793;
    const double omega = turn_rate >= min_turn_rate
      ? turn_rate
      : GRAVITY * tan_bank_30 / speed;
    const double radius = speed / omega;
    const double drift = wind > 0 ? wind * pi / omega : 0.;
    distance_m = 8. * radius + drift;
  } else
    distance_m = speed * 120.;

  return distance_m / 8.;
}

/**
 * True when a climb's scale should move to @p next.
 * The circle must grow or shrink by at least @p threshold.  A smaller
 * change stays put so a wobble in the turn does not move the map.
 */
[[nodiscard]] [[gnu::const]]
constexpr bool
CirclingScaleChanged(double current, double next,
                     double threshold) noexcept
{
  if (!(next > 0))
    return false;
  if (!(current > 0))
    return true;

  const double ratio = next > current ? next / current : current / next;
  /* ratio > 1: an unchanged scale is never a "change", even at
     threshold 1.0 (otherwise every follow frame would re-apply) */
  return ratio > 1. && ratio >= threshold;
}

/**
 * Turn auto-zoom off after a manual scale change.  No-op when
 * auto-zoom is already off, or while circling with circle-zoom.
 *
 * @return true if auto-zoom was disabled
 */
bool
DisableAutoZoomForManualScale() noexcept;
