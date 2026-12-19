// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>
#include <algorithm>

enum class SlopeShading: uint8_t {
  OFF,
  FIXED,
  SUN,
  WIND,
  TOP_LEFT,
  COUNT,
};

enum class Contours: uint8_t {
  OFF,
  MOUNTAINS,
  HIGHLANDS,
  LOWLANDS,
  SUPERFINE,
  FIXED_256,
  FIXED_128,
  FIXED_64,
  COUNT,
};

/**
 * Compute the contour spacing (in height-domain units) for the given
 * density preset. Adapts to the zoom level via pixel_size.
 *
 * @param contours the density preset
 * @param height_scale the terrain height bit-shift
 * @param pixel_size geographic size of one screen pixel (meters),
 * @return contour spacing in height-domain units, or 0 if contours
 *   are disabled
 */
[[gnu::const]]
unsigned
ContourSpacing(Contours contours, unsigned height_scale,
               double pixel_size) noexcept;

/**
 * Colour ramp index of a terrain height, measured from
 * @p height_offset.
 */
constexpr unsigned
RampIndex(int h, int height_offset, unsigned height_scale) noexcept
{
  return std::min(254u,
                  unsigned(std::max(0, h - height_offset)) >> height_scale);
}

struct TerrainRendererSettings {
  /** Number of available color ramps */
  static constexpr unsigned NUM_RAMPS = 20;

  /** Colours terrain relative to the aircraft altitude */
  static constexpr unsigned GA_RELATIVE_RAMP = 19;

  /** Used by SetDefaults(), and by the GA relative ramp without an altitude */
  static constexpr unsigned short DEFAULT_RAMP = 0;

  /**
   * Height on the GA relative ramp of the aircraft altitude: the
   * first ramp sample (16 m steps) that is red.
   */
  static constexpr int GA_RELATIVE_RED = 160;

  /** Map will show terrain */
  bool enable;

  /**
   * Apply slope shading to the terrain?
   */
  SlopeShading slope_shading;

  /** Terrain contrast percentage */
  short contrast;

  /** Terrain brightness percentage */
  short brightness;

  unsigned short ramp;

  /**
   * Draw contours on terrain?
   */
  Contours contours;

  /**
   * Set all attributes to the default values.
   */
  void SetDefaults();

  bool operator==(const TerrainRendererSettings &other) const {
    return enable == other.enable &&
      slope_shading == other.slope_shading &&
      contrast == other.contrast &&
      brightness == other.brightness &&
      ramp == other.ramp &&
      contours == other.contours;
  }

  bool operator!=(const TerrainRendererSettings &other) const {
    return !(*this == other);
  }
};

/**
 * Height offset for the GA relative ramp.  Terrain at or above
 * @p altitude gets a red ramp sample, terrain more than one colour
 * step below does not.
 */
[[gnu::const]]
int
GARelativeHeightOffset(double altitude, unsigned height_scale) noexcept;
