// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Geo/Gravity.hpp"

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
 * that circle during one turn.  @p turn_rate is radians per second.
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
    constexpr double two_pi = 6.283185307179586;
    const double omega = turn_rate >= min_turn_rate
      ? turn_rate
      : GRAVITY * tan_bank_30 / speed;
    const double radius = speed / omega;
    const double drift = wind > 0 ? wind * two_pi / omega : 0.;
    distance_m = 8. * radius + drift;
  } else
    distance_m = speed * 120.;

  return distance_m / 8.;
}

/**
 * True when a climb's scale should move to @p next.
 * One zoom step is a factor of sqrt(2); a smaller change stays put
 * so the map does not chase every sample of the turn.
 */
[[nodiscard]] [[gnu::const]]
constexpr bool
CirclingScaleChanged(double current, double next) noexcept
{
  if (!(next > 0))
    return false;
  if (!(current > 0))
    return true;

  const double ratio = next > current ? next / current : current / next;
  return ratio >= 1.41421356237;
}

/**
 * Turn auto-zoom off after a manual scale change.  No-op when
 * auto-zoom is already off, or while circling with circle-zoom.
 *
 * @return true if auto-zoom was disabled
 */
bool
DisableAutoZoomForManualScale() noexcept;
