// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "RasterRenderer.hpp"
#include "util/Serial.hpp"
#include "Terrain/TerrainSettings.hpp"
#include "Projection/CompareProjection.hpp"
#ifdef ENABLE_OPENGL
#include "Projection/MapLod.hpp"
#endif

#include <chrono>

class Canvas;
class WindowProjection;
class RasterTerrain;
struct ColorRamp;

class TerrainRenderer {
  const RasterTerrain &terrain;

  Serial terrain_serial;

protected:
  struct TerrainRendererSettings settings;

  CompareProjection compare_projection;

  Angle last_sun_azimuth = Angle::Zero();

  const ColorRamp *last_color_ramp = nullptr;
  double last_projection_scale = 0;
  unsigned last_contour_spacing = 0;
#ifdef ENABLE_OPENGL
  unsigned last_lod = MAP_LOD_COUNT;
#endif

  /* Tile arrivals rescan the whole grid.  Do that at most a few
     times a second so the UI thread can still move the map. */
  std::chrono::steady_clock::time_point tile_shade_not_before{};

  /* Pinch: keep the current grid and let the projection stretch
     it.  The next Generate() after this clears does one fill. */
  bool scale_in_flux = false;

  RasterRenderer raster_renderer;

public:
  TerrainRenderer(const RasterTerrain &_terrain);
  ~TerrainRenderer() {}

  TerrainRenderer(const TerrainRenderer &) = delete;
  TerrainRenderer &operator=(const TerrainRenderer &) = delete;

  /**
   * Flush the cache.
   */
  void Flush() {
#ifdef ENABLE_OPENGL
    raster_renderer.Invalidate();
#endif
    compare_projection.Clear();
  }

public:
  const TerrainRendererSettings &GetSettings() const {
    return settings;
  }

  [[gnu::pure]]
  bool AreContoursVisible() const noexcept {
    return raster_renderer.AreContoursVisible();
  }

  /**
   * Contour spacing (metres) used for the last generated terrain
   * image, or 0 if contours were disabled for that render.
   */
  [[gnu::pure]]
  unsigned GetContourSpacing() const noexcept {
    return last_contour_spacing;
  }

  void SetScaleInFlux(bool on) noexcept {
    scale_in_flux = on;
  }

  void SetSettings(const TerrainRendererSettings &_settings) {
    settings = _settings;
  }

#ifdef ENABLE_OPENGL
  /**
   * Force a fixed quantisation value, bypassing the idle-based
   * dynamic adjustment.  Call with q=1 for preview windows that
   * should always render at full resolution.
   */
  void SetQuantisationPixels(unsigned q) noexcept {
    raster_renderer.SetQuantisationPixels(q);
  }

  void SetUseCpuHillshade(bool cpu) noexcept {
    raster_renderer.SetUseCpuHillshade(cpu);
  }

  [[gnu::pure]]
  bool IsShaderHillshade() const noexcept {
    return raster_renderer.IsShaderHillshade();
  }
#endif

  /**
   * @return true if an image has been renderered and Draw() may be
   * called
   */
  bool Generate(const WindowProjection &map_projection,
                const Angle sunazimuth);

#ifdef ENABLE_OPENGL
  /** Bake a changed shade before the screen framebuffer is used. */
  void PrepareShade() const noexcept {
    raster_renderer.PrepareShade();
  }
#endif

  void Draw(Canvas &canvas, const WindowProjection &projection) const {
    raster_renderer.Draw(canvas, projection);
  }
};
