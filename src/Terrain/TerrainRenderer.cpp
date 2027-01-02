// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Terrain/TerrainRenderer.hpp"
#include "Terrain/RasterTerrain.hpp"
#include "Screen/Layout.hpp"
#include "ui/canvas/Ramp.hpp"
#include "Projection/WindowProjection.hpp"
#include "util/Macros.hpp"
#include "ui/event/Idle.hpp"
#include "LogFile.hpp"

#include <cassert>

static constexpr ColorRampEntry terrain_colors[][NUM_COLOR_RAMP_LEVELS] = {
  {
    {0, { 0x70, 0xc0, 0xa7 }},
    {250, { 0xca, 0xe7, 0xb9 }},
    {500, { 0xf4, 0xea, 0xaf }},
    {750, { 0xdc, 0xb2, 0x82 }},
    {1000, { 0xca, 0x8e, 0x72 }},
    {1250, { 0xde, 0xc8, 0xbd }},
    {1500, { 0xe3, 0xe4, 0xe9 }},
    {1750, { 0xdb, 0xd9, 0xef }},
    {2000, { 0xce, 0xcd, 0xf5 }},
    {2250, { 0xc2, 0xc1, 0xfa }},
    {2500, { 0xb7, 0xb9, 0xff }},
    {5000, { 0xb7, 0xb9, 0xff }},
    {6000, { 0xb7, 0xb9, 0xff }}
  },
  {
    {0, { 0x70, 0xc0, 0xa7 }},
    {500, { 0xca, 0xe7, 0xb9 }},
    {1000, { 0xf4, 0xea, 0xaf }},
    {1500, { 0xdc, 0xb2, 0x82 }},
    {2000, { 0xca, 0x8e, 0x72 }},
    {2500, { 0xde, 0xc8, 0xbd }},
    {3000, { 0xe3, 0xe4, 0xe9 }},
    {3500, { 0xdb, 0xd9, 0xef }},
    {4000, { 0xce, 0xcd, 0xf5 }},
    {4500, { 0xc2, 0xc1, 0xfa }},
    {5000, { 0xb7, 0xb9, 0xff }},
    {6000, { 0xb7, 0xb9, 0xff }},
    {7000, { 0xb7, 0xb9, 0xff }}
  },
  { // Imhof Type 7, geomteric 1.35 9
    {0, { 153, 178, 169 }},
    {368, { 180, 205, 181 }},
    {496, { 225, 233, 192 }},
    {670, { 255, 249, 196 }},
    {905, { 255, 249, 196 }},
    {1222, { 255, 219, 173 }},
    {1650, { 254, 170, 136 }},
    {2227, { 253, 107, 100 }},
    {3007, { 255, 255, 255 }},
    {5000, { 255, 255, 255 }},
    {6000, { 255, 255, 255 }},
    {7000, { 255, 255, 255 }},
    {8000, { 255, 255, 255 }}
  },
  { // Imhof Type 4, geomteric 1.5 8
    {0, { 175, 224, 203 }},
    {264, { 211, 237, 211 }},
    {396, { 254, 254, 234 }},
    {594, { 252, 243, 210 }},
    {891, { 237, 221, 195 }},
    {1336, { 221, 199, 175 }},
    {2004, { 215, 170, 148 }},
    {3007, { 255, 255, 255 }},
    {4000, { 255, 255, 255 }},
    {5000, { 255, 255, 255 }},
    {6000, { 255, 255, 255 }},
    {7000, { 255, 255, 255 }},
    {8000, { 255, 255, 255 }}
  },
  { // Imhof Type 12, geomteric  1.5 8
    {0, { 165, 220, 201 }},
    {399, { 219, 239, 212 }},
    {558, { 254, 253, 230 }},
    {782, { 254, 247, 211 }},
    {1094, { 254, 237, 202 }},
    {1532, { 254, 226, 207 }},
    {2145, { 254, 209, 204 }},
    {3004, { 255, 255, 255 }},
    {4000, { 255, 255, 255 }},
    {5000, { 255, 255, 255 }},
    {6000, { 255, 255, 255 }},
    {7000, { 255, 255, 255 }},
    {8000, { 255, 255, 255 }}
  },
  { // Imhof Atlas der Schweiz
    {0, { 47, 101, 147 }},
    {368, { 58, 129, 152 }},
    {496, { 117, 148, 153 }},
    {670, { 155, 178, 140 }},
    {905, { 192, 190, 139 }},
    {1222, { 215, 199, 137 }},
    {1650, { 229, 203, 171 }},
    {2227, { 246, 206, 171 }},
    {3007, { 252, 246, 244 }},
    {5001, { 252, 246, 244 }},
    {7000, { 252, 246, 244 }},
    {8000, { 252, 246, 244 }},
    {9000, { 252, 246, 244 }}
  },
  { // ICAO
    {0, { 180, 205, 181 }},
    {199, { 180, 205, 181 }},
    {200, { 225, 233, 192 }},
    {499, { 225, 233, 192 }},
    {500, { 255, 249, 196 }},
    {999, { 255, 249, 196 }},
    {1000, { 255, 219, 173 }},
    {1499, { 255, 219, 173 }},
    {1500, { 254, 170, 136 }},
    {1999, { 254, 170, 136 }},
    {2000, { 253, 107, 100 }},
    {2499, { 253, 107, 100 }},
    {2500, { 255, 255, 255 }}
  },
  { // Grey
    {0, { 220, 220, 220 }},
    {100, { 220, 220, 220 }},
    {200, { 220, 220, 220 }},
    {300, { 220, 220, 220 }},
    {500, { 220, 220, 220 }},
    {700, { 220, 220, 220 }},
    {1000, { 220, 220, 220 }},
    {1250, { 220, 220, 220 }},
    {1500, { 220, 220, 220 }},
    {1750, { 220, 220, 220 }},
    {2000, { 220, 220, 220 }},
    {2250, { 220, 220, 220 }},
    {2500, { 220, 220, 220 }}
  },
  { // White
    {0, { 255, 255, 255 }},
    {100, { 255, 255, 255 }},
    {200, { 255, 255, 255 }},
    {300, { 255, 255, 255 }},
    {500, { 255, 255, 255 }},
    {700, { 255, 255, 255 }},
    {1000, { 255, 255, 255 }},
    {1250, { 255, 255, 255 }},
    {1500, { 255, 255, 255 }},
    {1750, { 255, 255, 255 }},
    {2000, { 255, 255, 255 }},
    {2250, { 255, 255, 255 }},
    {2500, { 255, 255, 255 }}
  },

  /**
   * "Gaudy".  Imitates SeeYouMobile's default ramp.
   */
  {
    {0, { 0x00, 0x80, 0x00 }},
    {1000, { 0xff, 0xff, 0x00 }},
    {1500, { 0xc0, 0x20, 0x00 }},
    {2800, { 0xff, 0xff, 0xff }},
    {3000, { 0xff, 0xff, 0xff }},
    {3100, { 0xff, 0xff, 0xff }},
    {3200, { 0xff, 0xff, 0xff }},
    {3300, { 0xff, 0xff, 0xff }},
    {3400, { 0xff, 0xff, 0xff }},
    {3500, { 0xff, 0xff, 0xff }},
    {3600, { 0xff, 0xff, 0xff }},
    {3700, { 0xff, 0xff, 0xff }},
    {3800, { 0xff, 0xff, 0xff }},
  },
  { // Sandstone
    {0, { 255, 255, 255 }},
    {150, { 251, 227, 162 }},
    {305, { 235, 195, 132 }},
    {610, { 220, 162, 100 }},
    {915, { 209, 131, 69 }},
    {1500, { 205, 118, 48 }},
    {2000, { 202, 142, 114 }},
    {2500, { 222, 200, 189 }},
    {3000, { 227, 228, 233 }},
    {3500, { 219, 217, 239 }},
    {4000, { 206, 205, 245 }},
    {4500, { 194, 193, 255 }},
    {5000, { 183, 185, 255 }},
  },
  { // Pastel
    {0, { 255, 255, 255 }},
    {75, { 240, 238, 235 }},
    {150, { 226, 234, 179 }},
    {305, { 209, 219, 128 }},
    {610, { 236, 214, 176 }},
    {915, { 234, 193, 145 }},
    {1525, { 231, 188, 126 }},
    {2440, { 218, 170, 115 }},
    {3050, { 204, 129, 68 }},
    {3500, { 255, 255, 255 }},
    {4000, { 255, 255, 255 }},
    {5500, { 255, 255, 255 }},
    {6000, { 255, 255, 255 }},
  },
  { // Italian Avioportolano VFR Charts
    {0, { 255, 255, 255 }},
    {74, { 255, 255, 255 }},
    {75, { 245, 242, 237 }},
    {149, { 245, 242, 237 }},
    {150, { 235, 242, 204 }},
    {304, { 235, 242, 204 }},
    {305, { 212, 222, 140 }},
    {609, { 212, 222, 140 }},
    {610, { 242, 227, 199 }},
    {915, { 237, 204, 163 }},
    {1525, { 229, 194, 138 }},
    {2440, { 217, 181, 130 }},
    {3050, { 208, 134, 69 }},
  },
  { // German DFS VFR Chart
    {0, { 255, 255, 255 }},
    {150, { 243, 243, 243 }},
    {305, { 227, 227, 227 }},
    {610, { 206, 206, 206 }},
    {915, { 208, 208, 208 }},
    {1525, { 193, 193, 193 }},
    {3050, { 126, 126, 126 }},
    {4500, { 255, 255, 255 }},
    {5000, { 255, 255, 255 }},
    {6500, { 255, 255, 255 }},
    {7000, { 255, 255, 255 }},
    {8500, { 255, 255, 255 }},
    {9000, { 255, 255, 255 }}
  },
  { // French SIA VFR Chart
    {0, { 255, 255, 255 }},
    {305, { 250, 249, 227 }},
    {610, { 251, 250, 201 }},
    {915, { 253, 235, 165 }},
    {1525, { 250, 210, 147 }},
    {2440, { 249, 178, 126 }},
    {3050, { 217, 236, 240 }},
    {4500, { 255, 255, 255 }},
    {5000, { 255, 255, 255 }},
    {6500, { 255, 255, 255 }},
    {7000, { 255, 255, 255 }},
    {8500, { 255, 255, 255 }},
    {9000, { 255, 255, 255 }}
  },
  { // High Contrast
    {0, { 255, 247, 239 }},
    {200, { 225, 225, 225 }},
    {300, { 242, 242, 242 }},
    {400, { 204, 223, 192 }},
    {500, { 153, 199, 144 }},
    {700, { 51, 151, 48 }},
    {900, { 255, 255, 0 }},
    {1500, { 192, 128, 0 }},
    {2000, { 139, 22, 0 }},
    {3500, { 255, 255, 255 }},
    {4500, { 175, 202, 242 }},
    {5500, { 175, 202, 242 }},
    {6000, { 175, 202, 242 }},
   },
   { // High Contrast low lands
    {0, { 255, 247, 239 }},
    {20, { 225, 225, 225 }},
    {30, { 242, 242, 242 }},
    {40, { 204, 223, 192 }},
    {50, { 153, 199, 144 }},
    {70, { 51, 151, 48 }},
    {90, { 255, 255, 0 }},
    {110, { 192, 128, 0 }},
    {130, { 139, 22, 0 }},
    {150, { 255, 255, 255 }},
    {170, { 175, 202, 242 }},
    {190, { 175, 202, 242 }},
    {210, { 175, 202, 242 }},
   },
   { // Very low lands
    {0, { 2, 77, 17 }}, 
    {15,  { 2, 122, 58 }},
    {25,  { 11, 128, 66 }},
    {35,  { 6, 97, 19 }},
    {45,  { 9, 110, 23 }},
    {60,  { 11, 125, 27 }},
    {70,  { 14, 140, 32 }},
    {80,  { 18, 163, 39 }},
    {95,  { 22, 196, 47}},
    {105, { 122, 184, 29 }},
    {115, { 186, 186, 17 }},
    {130, { 135, 134, 134 }},
    {145, { 232, 230, 230 }},
   },
  { // Imhof Atlas lite
    {0, { 193, 217, 236 }},
    {400, { 133, 160, 165 }},
    {500, { 117, 148, 153 }},
    {670, { 155, 178, 140 }},
    {905, { 192, 190, 139 }},
    {1222, { 215, 199, 137 }},
    {1650, { 229, 203, 171 }},
    {2227, { 246, 206, 171 }},
    {3007, { 252, 246, 244 }},
    {5001, { 252, 246, 244 }},
    {7000, { 252, 246, 244 }},
    {8000, { 252, 246, 244 }},
    {9000, { 252, 246, 244 }}
  },
  { // GA relative: red from 150 m; see GA_RELATIVE_RED
    {0, { 227, 255, 224 }},
    {50, { 227, 255, 224 }},
    {51, { 255, 255, 0 }},
    {120, { 255, 255, 0 }},
    {149, { 255, 100, 50 }},
    {150, { 255, 0, 0 }},
    {300, { 255, 0, 0 }},
    {500, { 220, 0, 0 }},
    {700, { 200, 0, 0 }},
    {900, { 180, 0, 0 }},
    {1100, { 150, 0, 0 }},
    {1300, { 120, 0, 0 }},
    {3500, { 100, 0, 0 }}
  },
};
static_assert(ARRAY_SIZE(terrain_colors) == TerrainRendererSettings::NUM_RAMPS,
              "mismatched size");
/* GA_RELATIVE_RED must be the first 16 m sample that is red */
static_assert(terrain_colors[TerrainRendererSettings::GA_RELATIVE_RAMP][5].h <=
              TerrainRendererSettings::GA_RELATIVE_RED);
static_assert(terrain_colors[TerrainRendererSettings::GA_RELATIVE_RAMP][4].h >
              TerrainRendererSettings::GA_RELATIVE_RED - 16);

static constexpr ColorRamp terrain_ramps[] = {
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[0], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[1], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[2], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[3], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[4], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[5], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[6], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[7], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[8], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[9], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[10], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[11], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[12], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[13], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[14], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[15], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[16], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[17], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[18], nullptr },
  { false, NUM_COLOR_RAMP_LEVELS, terrain_colors[19], nullptr },
};
static_assert(ARRAY_SIZE(terrain_ramps) == TerrainRendererSettings::NUM_RAMPS,
              "mismatched size");

// map scale is approximately 2 points on the grid
// therefore, want one to one mapping if mapscale is 0.5
// there are approx 30 pixels in mapscale
// 240/QUANTISATION_PIXELS resolution = 6 pixels per terrain
// (mapscale/30)  km/pixels
//        0.250   km/terrain
// (0.25*30/mapscale) pixels/terrain
//  mapscale/(0.25*30)
//  mapscale/7.5 terrain units/pixel
//
// this is for TerrainInfo.StepSize = 0.0025;
TerrainRenderer::TerrainRenderer(const RasterTerrain &_terrain)
  :terrain(_terrain)
{
  settings.SetDefaults();
}

#ifdef ENABLE_OPENGL
/**
 * Checks if the size difference of any dimension is more than a
 * factor of two.  This is used to check whether the terrain has to be
 * redrawn after zooming in.
 */
static bool
IsLargeSizeDifference(const GeoBounds &a, const GeoBounds &b)
{
  assert(a.IsValid());
  assert(b.IsValid());

  return a.GetWidth().Native() > 2 * b.GetWidth().Native() ||
    a.GetHeight().Native() > 2 * b.GetHeight().Native();
}
#endif

bool
TerrainRenderer::Generate(const WindowProjection &map_projection,
                          const Angle sunazimuth,
                          std::optional<double> altitude)
{
#ifdef ENABLE_OPENGL
  /* A pinch changes the scale every event.  Rescanning each one
     is the hitch.  Draw the stored grid through the live
     projection until the gesture ends. */
  if (scale_in_flux && raster_renderer.HasGrid()) {
#ifdef STOP_WATCH
    LogFmt("Terrain hold");
#endif
    return true;
  }

  /* Call once — the helper mutates quantisation_pixels. */
  const bool quantisation_improved = raster_renderer.UpdateQuantisation();
  raster_renderer.SetSunFromAzimuth(sunazimuth, settings.brightness,
                                    settings.contrast);
  const bool sun_ok = raster_renderer.IsShaderHillshade() ||
    sunazimuth.CompareRoughly(last_sun_azimuth);
#else
  constexpr bool quantisation_improved = false;
  const bool sun_ok = sunazimuth.CompareRoughly(last_sun_azimuth);
#endif

  const bool panning = !IsUserIdle(750);

  const unsigned height_scale = 4;

  /* GA relative: whole colour steps, so the CPU image is not
     rebuilt for every metre of climb. */
  int height_offset = 0;
  if (settings.ramp == TerrainRendererSettings::GA_RELATIVE_RAMP &&
      altitude.has_value())
    height_offset = GARelativeHeightOffset(*altitude, height_scale);
  raster_renderer.SetHeightOffset(height_offset);

  /* The shader reads the offset in Draw().  The CPU image has it
     baked in and must be rebuilt when it changes. */
#ifdef ENABLE_OPENGL
  const bool offset_ok = raster_renderer.IsShaderHillshade() ||
    height_offset == last_height_offset;
#else
  const bool offset_ok = height_offset == last_height_offset;
#endif

  const double screen_pixel_size =
    1.0 / map_projection.GetScale();
  const double dpi_factor =
    Layout::ScalePenWidth(1024u) / 1024.0;
  const double contour_pixel_size = screen_pixel_size * dpi_factor *
    std::max(1u, raster_renderer.GetQuantisationPixels() / 2u);
  last_contour_spacing = ContourSpacing(settings.contours, height_scale,
                                        contour_pixel_size);
#ifdef ENABLE_OPENGL
  raster_renderer.SetContourSpacing(last_contour_spacing);
#endif

  /* Exact same view: reuse without consulting overscan bounds.
     Near the map edge, overscan is clipped so old_bounds.IsInside()
     can fail even when the projection is unchanged.  Use
     CompareExact (not tolerant Compare) so a tiny pan cannot skip
     the IsInside coverage check.
     While a finger is down, ignore a newer tile serial.  Each
     arrival would otherwise rescan the whole height matrix on the
     UI thread, and a pan hitch repeats until the finger lifts. */
#ifdef ENABLE_OPENGL
  const bool tiles_current =
    terrain_serial == terrain.GetSerial() || panning;
#else
  const bool tiles_current = terrain_serial == terrain.GetSerial();
#endif
  const bool image_current =
    settings.contours == Contours::OFF ||
#ifdef ENABLE_OPENGL
    raster_renderer.IsShaderHillshade() ||
#endif
    map_projection.GetScale() == last_projection_scale;

#ifdef ENABLE_OPENGL
  /* Each finished tile used to rescan and reshade the whole grid
     on the UI thread.  Keep the picture and catch up a few times
     a second. */
  if (!panning && !quantisation_improved && sun_ok && offset_ok &&
      image_current &&
      compare_projection.CompareExact(map_projection) &&
      !tiles_current) {
    const auto now = std::chrono::steady_clock::now();
    if (now < tile_shade_not_before)
      return true;
    tile_shade_not_before = now + std::chrono::milliseconds(250);
  }
#endif

  if (!quantisation_improved &&
      compare_projection.CompareExact(map_projection) &&
      tiles_current &&
      sun_ok &&
      offset_ok &&
      image_current)
    return true;

#ifdef ENABLE_OPENGL
  const GeoBounds &old_bounds = raster_renderer.GetBounds();
  GeoBounds new_bounds = map_projection.GetScreenBounds();
  assert(new_bounds.IsValid());

  {
    RasterTerrain::Lease map(terrain);
    if (!new_bounds.IntersectWith(map->GetBounds()))
      /* map is outside of visible screen area */
      return false;
  }

  /* While the finger is down, ScanMap slides the picture and reads
     only the strip that entered from the direction of the pan.
     This reuse is for a still view whose samples are already
     current. */
  if (!panning &&
      !quantisation_improved &&
      old_bounds.IsValid() && old_bounds.IsInside(new_bounds) &&
      !IsLargeSizeDifference(old_bounds, new_bounds) &&
      tiles_current &&
      sun_ok &&
      offset_ok &&
      image_current) {
    /* CPU contours need a rebuild when zoom changes the interval.
       The shader updates contour_div as a uniform. */
    compare_projection = CompareProjection(map_projection);
    return true;
  }

#endif

  compare_projection = CompareProjection(map_projection);

  last_sun_azimuth = sunazimuth;
  last_height_offset = height_offset;

  const bool do_water = true;
  const int interp_levels = 2;
  const bool is_terrain = true;
  const bool do_shading = is_terrain &&
                          settings.slope_shading != SlopeShading::OFF;

  /* Without an altitude, aircraft-relative colours would be invalid
     data: use a normal ramp. */
  const unsigned ramp =
    settings.ramp == TerrainRendererSettings::GA_RELATIVE_RAMP &&
    !altitude.has_value()
    ? TerrainRendererSettings::DEFAULT_RAMP
    : settings.ramp;
  const ColorRamp *const color_ramp = &terrain_ramps[ramp];
  if (color_ramp != last_color_ramp) {
    raster_renderer.PrepareColorTable(color_ramp, do_water,
                                      height_scale, interp_levels);
    last_color_ramp = color_ramp;
  }

  {
    RasterTerrain::Lease map(terrain);
    raster_renderer.ScanMap(map, map_projection, !tiles_current);
  }

  /* A pan only reads the strip that entered the view.  A tile that
     finishes loading during that pan still has to be scanned through
     the middle once the map is still, so keep the old serial until
     then. */
  if (terrain_serial == terrain.GetSerial() || !panning)
    terrain_serial = terrain.GetSerial();

#ifdef ENABLE_OPENGL
  /* A finger move smaller than one sample used to rebuild the
     whole slope bitmap.  The colours are already right. */
  if (!raster_renderer.IsHeightMatrixChanged() &&
      (raster_renderer.IsShaderHillshade() ||
       (sun_ok && offset_ok &&
        map_projection.GetScale() == last_projection_scale)))
    return true;
#endif

  raster_renderer.GenerateImage(do_shading, height_scale,
                                settings.contrast, settings.brightness,
                                sunazimuth,
                                last_contour_spacing);

  last_projection_scale = map_projection.GetScale();

  return true;
}
