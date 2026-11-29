// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Terrain/RasterTileCache.hpp"
#include "Terrain/RasterTraits.hpp"
#include "TestUtil.hpp"

extern "C" {
#include "jasper/jas_seq.h"
}

/**
 * A 257×256 DEM with 256-wide tiles leaves a 1-column trailing tile.
 * Step/overview mid-phase can lie past that column; the fill must
 * still vary along the long axis instead of repeating one sample.
 */
int main()
{
  plan_tests(7);

  constexpr unsigned WIDTH = 257;
  constexpr unsigned HEIGHT = 256;
  constexpr unsigned TILE = 256;

  RasterTileCache cache;
  ok1(cache.SetSize({WIDTH, HEIGHT}, {TILE, TILE}, {2, 1}));
  cache.SetLatLonBounds(-0.25, 0.25, -0.25, 0.25);
  ok1(cache.IsValid());

  jas_matrix_t *m = jas_matrix_create(HEIGHT, 1);
  for (unsigned y = 0; y < HEIGHT; ++y)
    jas_matrix_set(m, y, 0, int(100 + y));

  cache.PutOverviewTile(1, {TILE, 0}, {WIDTH, HEIGHT}, *m);
  jas_matrix_destroy(m);

  /* Fine tile not loaded — GetHeight falls back to the step grid. */
  const int h_near =
    cache.GetHeight({TILE, 2}).GetValueOr0();
  const int h_far =
    cache.GetHeight({TILE, 40}).GetValueOr0();

  ok1(h_near > 0);
  ok1(h_near != h_far);

  /* Overview still has height variation on the trailing column. */
  const int o_near =
    cache.GetInterpolatedHeight(
      {TILE << RasterTraits::SUBPIXEL_BITS,
       2u << RasterTraits::SUBPIXEL_BITS}).GetValueOr0();
  const int o_far =
    cache.GetInterpolatedHeight(
      {TILE << RasterTraits::SUBPIXEL_BITS,
       80u << RasterTraits::SUBPIXEL_BITS}).GetValueOr0();
  ok1(o_near != o_far);

  /* Oversized DEM: SetSize must reject (overview alone too big). */
  RasterTileCache huge;
  ok1(!huge.SetSize({1u << 20, 1u << 20}, {TILE, TILE}, {1, 1}));
  ok1(!huge.IsValid());

  return exit_status();
}
