// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "MapWindow/UserMapScale.hpp"
#include "Geo/Gravity.hpp"
#include "TestUtil.hpp"

int
main()
{
  plan_tests(15 + 9 + 9 + 2);

  PinchZoom pinch{100, 200};
  ok1(!pinch.Update(120, 200));
  ok1(pinch.Update(150, 200));
  ok1(pinch.RecordChange(200, 160));

  // A new phase starts with the fingers still on the map.
  pinch.Restart(150, 160);
  ok1(!pinch.changed);
  ok1(!pinch.Update(151, 160));
  ok1(!pinch.Update(180, 160));
  ok1(pinch.Update(190, 160));
  ok1(!pinch.RecordChange(160, 160 + 1e-12));
  ok1(!pinch.changed);

  MapSettings settings{};
  settings.circling_zoom = CirclingZoomMode::OFF;
  ok1(!settings.HasSeparateCirclingScale());
  ok1(!ShouldSwitchZoom(settings.circling_zoom, true, false));
  ok1(!ShouldSwitchZoom(settings.circling_zoom, false, false));
  settings.circling_zoom = CirclingZoomMode::MANUAL;
  ok1(settings.HasSeparateCirclingScale());
  ok1(ShouldSwitchZoom(settings.circling_zoom, true, false));
  ok1(ShouldSwitchZoom(settings.circling_zoom, false, false));
  ok1(!ShouldSwitchZoom(settings.circling_zoom, true, true));
  settings.ToggleCirclingZoom();
  ok1(settings.circling_zoom == CirclingZoomMode::OFF);
  settings.ToggleCirclingZoom();
  ok1(settings.circling_zoom == CirclingZoomMode::MANUAL);
  settings.circling_zoom = CirclingZoomMode::AUTOMATIC;
  ok1(settings.HasSeparateCirclingScale());
  ok1(ShouldSwitchZoom(settings.circling_zoom, true, true));

  ok1(PhaseMapScale(0, false) == 0);
  ok1(PhaseMapScale(-1, true) == 0);

  /* Two minutes at 20 m/s is 2400 m.  GetMapScale is that over 8. */
  ok1(equals(PhaseMapScale(20, false), 20. * 15.));

  /* No measured turn: 30 degrees at this speed.  The scale number
     equals that radius. */
  constexpr double tan_bank = 0.57735026919;
  const double radius_30 = 20. * 20. / (GRAVITY * tan_bank);
  ok1(equals(PhaseMapScale(20, true), radius_30));

  /* 15 degrees at 8.5 m/s.  Four diameters, so the scale equals the
     radius.  10 km/h of wind is the drift during half a turn. */
  constexpr double tan_15 = 0.267949192431;
  const double omega = GRAVITY * tan_15 / 8.5;
  const double radius = 8.5 / omega;
  ok1(equals(PhaseMapScale(8.5, true, omega), radius));
  const double wind = 10. / 3.6;
  const double drift = wind * 3.141592653589793 / omega;
  ok1(equals(PhaseMapScale(8.5, true, omega, wind),
             radius + drift / 8.));

  ok1(!CirclingScaleChanged(100, 0, 2.));
  ok1(CirclingScaleChanged(0, 100, 2.));
  ok1(!CirclingScaleChanged(100, 130, 2.));
  ok1(!CirclingScaleChanged(100, 150, 2.));
  ok1(CirclingScaleChanged(100, 200, 2.));
  ok1(CirclingScaleChanged(200, 100, 2.));

  /* A lower threshold follows smaller circle changes. */
  ok1(!CirclingScaleChanged(100, 130, 1.5));
  ok1(CirclingScaleChanged(100, 150, 1.5));

  /* An unchanged scale is never a change, even at threshold 1.0. */
  ok1(!CirclingScaleChanged(100, 100, 1.));

  return exit_status();
}
