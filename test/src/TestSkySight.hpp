// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

static constexpr unsigned N_SKYSIGHT_FORECAST_UTILS =
  4 + 14 + 6 + 4 + 5 + 20 + 12 + 15 + 15 + 24;
void TestSkySightForecastUtils();

static constexpr unsigned N_SKYSIGHT_REQUEST_POLICY = 65;
void TestSkySightRequestPolicy();

static constexpr unsigned N_SKYSIGHT_LIVE_TILE_UTILS = 12;
void TestSkySightLiveTileUtils();

static constexpr unsigned N_SKYSIGHT_PARSE =
  20 + 31 + 25 + 22 + 15 + 13 + 11 + 5;
void TestSkySightParse();

static constexpr unsigned N_SKYSIGHT_TILES = 4 + 9 + 39 + 12 + 38 + 6;
void TestSkySightTiles();
