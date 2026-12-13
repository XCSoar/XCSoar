// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestSkySight.hpp"
#include "TestUtil.hpp"

int
main()
{
  plan_tests(N_SKYSIGHT_FORECAST_UTILS
             + N_SKYSIGHT_CONTOUR_RASTER
             + N_SKYSIGHT_REGION_TIME
             + N_SKYSIGHT_REQUEST_POLICY
             + N_SKYSIGHT_LIVE_TILE_UTILS
             + N_SKYSIGHT_PARSE
             + N_SKYSIGHT_TILES);

  TestSkySightForecastUtils();
  TestSkySightContourRaster();
  TestSkySightRegionTime();
  TestSkySightRequestPolicy();
  TestSkySightLiveTileUtils();
  TestSkySightParse();
  TestSkySightTiles();

  return exit_status();
}
