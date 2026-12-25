// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestSkySight.hpp"
#include "Weather/SkySight/LiveTileUtils.hpp"
#include "TestUtil.hpp"

static void
TestLiveTileResolution()
{
  const GeoBitmap::TileData tile{8, 103, 207};
  const auto parent = SkySight::GetTileAncestor(tile, 6);
  ok1(parent.zoom == 6);
  ok1(parent.x == 25);
  ok1(parent.y == 51);

  ok1(SkySight::SelectLiveTileZoom(8, 1) == 7);
  ok1(SkySight::SelectLiveTileZoom(9, 1) == 8);
  ok1(SkySight::SelectLiveTileZoom(1, 1) == 1);
  ok1(SkySight::GetLiveTileMapZoomMaximum(8) == 9);
  ok1(SkySight::GetLiveTileMapZoomMaximum(GeoBitmap::MAX_TILE_ZOOM) ==
      GeoBitmap::MAX_TILE_ZOOM);

  constexpr std::array<unsigned, 3> newest_tie{2, 2, 1};
  ok1(SkySight::SelectCoherentLiveTileTimestamp(10'000, newest_tie) ==
      10'000);
  constexpr std::array<unsigned, 3> older_complete{1, 4, 2};
  ok1(SkySight::SelectCoherentLiveTileTimestamp(10'000, older_complete) ==
      9'400);
  /* a radar that reports every five minutes */
  ok1(SkySight::SelectCoherentLiveTileTimestamp(10'000, older_complete,
                                                 300) == 9'700);
  constexpr std::array<unsigned, 3> empty_coverage{};
  ok1(SkySight::SelectCoherentLiveTileTimestamp(10'000, empty_coverage) == 0);
}

void
TestSkySightLiveTileUtils()
{
  TestLiveTileResolution();
}
