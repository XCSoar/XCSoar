// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

static constexpr unsigned N_SKYSIGHT_FORECAST_UTILS =
  4 + 14 + 6 + 4 + 5 + 20 + 12 + 15 + 15 + 24;
void TestSkySightForecastUtils();

static constexpr unsigned N_SKYSIGHT_CONTOUR_RASTER =
  16 + 11 + 3 + 5 + 5 + 16 + 11 + 8 + 3 + 4 + 5 + 2 + 6 + 3 + 11 +
  12;
void TestSkySightContourRaster();

static constexpr unsigned N_SKYSIGHT_REGION_TIME = 2;
void TestSkySightRegionTime();

static constexpr unsigned N_SKYSIGHT_REQUEST_POLICY = 69;
void TestSkySightRequestPolicy();

static constexpr unsigned N_SKYSIGHT_LIVE_TILE_UTILS = 12;
void TestSkySightLiveTileUtils();

static constexpr unsigned N_SKYSIGHT_PARSE =
  20 + 31 + 25 + 22 + 15 + 13 + 11 + 5;
void TestSkySightParse();

static constexpr unsigned N_SKYSIGHT_TILES = 4 + 9 + 39 + 12 + 38 + 6;
void TestSkySightTiles();
