// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Terrain/TerrainSettings.hpp"
#include "TestUtil.hpp"

/* The ramp height whose colour terrain at @p h gets, as in
   RampIndex() in RasterRenderer.cpp. */
static int
RampSample(int h, int offset, unsigned height_scale) noexcept
{
  return ((h - offset) >> height_scale) << height_scale;
}

int
main()
{
  constexpr unsigned height_scale = 4;
  constexpr int red = TerrainRendererSettings::GA_RELATIVE_RED;

  plan_tests(2);

  bool at_or_above_is_red = true;
  bool far_below_is_not_red = true;
  for (int altitude = -500; altitude <= 5000; ++altitude) {
    const int offset = GARelativeHeightOffset(altitude, height_scale);
    at_or_above_is_red &=
      RampSample(altitude, offset, height_scale) >= red &&
      RampSample(altitude + 1, offset, height_scale) >= red;
    far_below_is_not_red &=
      RampSample(altitude - 16, offset, height_scale) < red;
  }

  ok1(at_or_above_is_red);
  ok1(far_below_is_not_red);

  return exit_status();
}