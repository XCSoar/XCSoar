// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Terrain/HeightMatrix.hpp"

#ifdef ENABLE_OPENGL
#include "Geo/GeoBounds.hpp"
#include "util/AllocatedArray.hxx"
#endif

#include <cstdint>
#include <memory>

static constexpr unsigned NUM_COLOR_RAMP_LEVELS = 13;

class Angle;
class Canvas;
class RasterMap;
class WindowProjection;
class RawBitmap;
struct RawColor;
struct ColorRamp;
struct ColumnContourPending;
struct ColorRampAlpha;

#ifdef ENABLE_OPENGL
class GLTexture;
class GLFrameBuffer;
#endif

class RasterRenderer {
  /** screen dimensions in coarse pixels */
  unsigned quantisation_pixels = 2;

#ifdef ENABLE_OPENGL
  /**
   * The value of #quantisation_pixels that was used in the last
   * ScanMap() call.
   */
  unsigned last_quantisation_pixels = -1;

  /** when true, #quantisation_pixels is fixed and
      UpdateQuantisation() becomes a no-op */
  bool fixed_quantisation = false;

  /**
   * Lower bound for the idle-based quantisation heuristic in
   * UpdateQuantisation() (slow CPUs only; fast hosts stay at 1).
   * Terrain leaves this at 1 (allowing full resolution when idle);
   * RASP raises it to suppress the step to 1.
   */
  unsigned min_quantisation_pixels = 1;
#endif

  /**
   * Step size used for slope calculations.  Slope shading is disabled
   * when this attribute is 0.
   */
  unsigned quantisation_effective = 0;

#ifdef ENABLE_OPENGL
  /**
   * The area that was rendered previously into the #HeightMatrix and
   * the #RawBitmap.  This attribute is used to decide whether the
   * texture has to be redrawn.
   */
  GeoBounds bounds = GeoBounds::Invalid();

  bool height_matrix_changed = false;

  /* Edge ScrollMap() vacated.  UploadHeightTexture() sends only
     that rectangle. */
  unsigned dirty_row_y = 0, dirty_row_h = 0;
  unsigned dirty_col_x = 0, dirty_col_w = 0;

  /* Texel where logical sample (0, 0) is stored.  A pan moves
     this and uploads only the new edge. */
  unsigned height_origin_x = 0, height_origin_y = 0;
  int height_scroll_east = 0, height_scroll_north = 0;
  bool height_scrolled = false;
  AllocatedArray<uint8_t> height_upload;

  std::unique_ptr<GLTexture> height_texture;
  std::unique_ptr<GLTexture> ramp_texture;
  std::unique_ptr<uint8_t[]> ramp_rgba;
  bool shader_hillshade = false;
  /** --cpu-shade on RunTerrainRenderer: skip the hillshade shader. */
  bool use_cpu_hillshade = false;
  bool ramp_texture_dirty = true;
  int sun_sx = 0, sun_sy = 0, sun_sz = 255;
  int contrast_for_draw = 65;
  unsigned height_scale_for_draw = 4;
  double height_slope_factor_for_draw = 1;
  bool shading_for_draw = true;
  unsigned contour_div_for_draw = 0;

  /* Baked shade.  The colour depends on the height texels and the
     light, not on the screen, so a frame samples this texture.
     A scroll rebakes only the new strip plus the neighbour margin. */
  struct ShadeKey {
    int sx = 0, sy = 0, sz = 0, contrast = 0;
    unsigned height_scale = 0;
    unsigned q = 0;
    unsigned contour_div = 0;
    unsigned contour_thickness = 0;
    unsigned ramp_epoch = 0;
    float slope = 0;
    bool shading = false;

    [[nodiscard]]
    bool operator==(const ShadeKey &) const noexcept = default;
  };

  struct ShadeRect {
    unsigned x, y, w, h;
  };

  static constexpr unsigned MAX_SHADE_RECTS = 8;

  mutable std::unique_ptr<GLTexture> shade_texture;
  mutable std::unique_ptr<GLFrameBuffer> shade_fbo;
  mutable ShadeKey baked_key{};
  mutable ShadeRect shade_rects[MAX_SHADE_RECTS]{};
  mutable unsigned n_shade_rects = 0;
  unsigned ramp_epoch = 0;
  mutable bool shade_full = true;
  mutable bool baked_valid = false;
  mutable bool bake_unsupported = false;
#endif

  HeightMatrix height_matrix;
  RawBitmap *image = nullptr;

  unsigned char *contour_column_base = nullptr;

  /**
   * Contour line thickness in pixels, computed from display DPI.
   */
  unsigned contour_thickness = 1;

  /**
   * Per-column deferred contour expansion. For contour lines thicker than 1,
   * this array tracks upcoming pixels that are part of a contour line 
   * from higher up and do not need to be rendered as terrain.
   */
  ColumnContourPending *contour_pending = nullptr;

  double pixel_size = 0;

  RawColor *color_table = nullptr;

  /**
   * True if the current color table was prepared with alpha channel support.
   * This affects how the image should be drawn (with or without alpha blending).
   */
  bool has_alpha = false;

public:
  RasterRenderer() noexcept;
  ~RasterRenderer() noexcept;

  RasterRenderer(const RasterRenderer &) = delete;
  RasterRenderer &operator=(const RasterRenderer &) = delete;

  unsigned GetQuantisationPixels() const noexcept {
    return quantisation_pixels;
  }

  /**
   * Returns true if contour lines are currently rendered (i.e. not
   * suppressed due to extreme zoom-out).
   */
  [[gnu::pure]]
  bool AreContoursVisible() const noexcept {
    return quantisation_effective > 0;
  }

#ifdef ENABLE_OPENGL
  void Invalidate() noexcept {
    bounds.SetInvalid();
  }

  /**
   * Force a specific quantisation value.  Useful for preview
   * windows that should always render at full resolution
   * regardless of user idle state.
   */
  void SetQuantisationPixels(unsigned q) noexcept {
    quantisation_pixels = q < 1 ? 1u : q;
#ifdef ENABLE_OPENGL
    fixed_quantisation = true;
#endif
  }

  /**
   * Set the lower bound for the idle-based quantisation heuristic (see
   * #min_quantisation_pixels).
   */
  void SetMinQuantisationPixels(unsigned q) noexcept {
    min_quantisation_pixels = q < 1 ? 1u : q;
  }

  /**
   * Calculate a new #quantisation_pixels value.
   *
   * @return true if the new #quantisation_pixels value is smaller
   * than the previous one (redraw needed)
   */
  bool UpdateQuantisation() noexcept;

  const GeoBounds &GetBounds() const noexcept {
    return bounds;
  }

  /**
   * Use the CPU GenerateSlopeImage() path even on OpenGL (A/B tests).
   */
  void SetUseCpuHillshade(bool cpu) noexcept {
    use_cpu_hillshade = cpu;
    if (cpu)
      shader_hillshade = false;
  }

  [[gnu::pure]]
  bool IsShaderHillshade() const noexcept {
    return shader_hillshade;
  }

  /** True when a height grid is already stored for Draw(). */
  [[gnu::pure]]
  bool HasGrid() const noexcept {
    return bounds.IsValid() &&
      height_matrix.GetSize().x > 1 &&
      height_matrix.GetSize().y > 1;
  }

  void SetSunFromAzimuth(Angle sunazimuth, int brightness,
                         int contrast) noexcept;

  /**
   * Contour interval as a height divisor (power of two), or 0 to
   * disable.  Refreshes the baked shade; the height grid stays.
   */
  void SetContourSpacing(unsigned contour_spacing) noexcept;

  /**
   * Write any pending shade into its texture.  Call this before
   * drawing to the screen: binding the shade framebuffer mid-frame
   * discards the on-screen picture on tile-based GPUs.
   */
  void PrepareShade() const noexcept {
    BakeShade();
  }
#endif

  /**
   * Fills the color_table array with precomputed colors for 256 height and
   * 64 illumination levels. This is used to speed up the rendering by
   * preventing the same color calculations over and over again.
   *
   * This version uses RGB colors (no alpha channel).
   */
  void PrepareColorTable(const ColorRamp *color_ramp, bool do_water,
                         unsigned height_scale, int interp_levels) noexcept;

  /**
   * Fills the color_table array with precomputed colors including alpha
   * channel for 256 height and 64 illumination levels.
   *
   * This version uses RGBA colors (with alpha channel for transparency).
   */
  void PrepareColorTableAlpha(const ColorRamp *color_ramp, bool do_water,
                              unsigned height_scale, int interp_levels) noexcept;

  /**
   * Scan the map and fill the height matrix.
   *
   * @param force_full replace every sample.  Used when newly loaded
   * fine tiles must show through the middle of the picture, not only
   * on the edge that just entered the view.
   */
  void ScanMap(const RasterMap &map,
               const WindowProjection &projection,
               bool force_full = false) noexcept;

#ifdef ENABLE_OPENGL
  /**
   * True when the last ScanMap() changed samples that still need
   * uploading.
   */
  [[gnu::pure]]
  bool IsHeightMatrixChanged() const noexcept {
    return height_matrix_changed;
  }
#endif

  /**
   * Make a gradient map from min_h to max_h, default left to right
   */
  void FillGradient(UnsignedPoint2D size,
                    int16_t min_h, int16_t max_h,
                    bool vertical = false) noexcept;

  /**
   * Convert the height matrix into the image.
   *
   * @param contour_spacing draw contour lines every N height-domain units;
   * 0 disables contours.  Useful values are powers of two.
   */
  void GenerateImage(bool do_shading,
                     unsigned height_scale, int contrast, int brightness,
                     const Angle sunazimuth,
                     unsigned contour_spacing) noexcept;

  const RawBitmap &GetImage() const noexcept {
    return *image;
  }

  /**
   * @param alpha overall layer opacity (0.0=transparent, 1.0=opaque)
   */
  void Draw(Canvas &canvas, const WindowProjection &projection,
            bool transparent_white=false,
            float alpha=1.0f) const noexcept;

protected:
  /**
   * Convert the height matrix into the image, without shading.
   */
  void GenerateUnshadedImage(unsigned height_scale,
                             unsigned contour_height_scale) noexcept;

  /**
   * Convert the height matrix into the image, with slope shading.
   */
  void GenerateSlopeImage(unsigned height_scale, int contrast,
                          int sx, int sy, int sz,
                          unsigned contour_height_scale,
                          unsigned y0 = 0, unsigned y1 = ~0u,
                          unsigned x0 = 0, unsigned x1 = ~0u) noexcept;

  /**
   * Convert the height matrix into the image, with slope shading.
   * The optional rectangle shades only that part of the bitmap.
   */
  void GenerateSlopeImage(unsigned height_scale,
                          int contrast, int brightness,
                          Angle sunazimuth,
                          unsigned contour_height_scale,
                          unsigned y0 = 0, unsigned y1 = ~0u,
                          unsigned x0 = 0, unsigned x1 = ~0u) noexcept;

private:
  void ContourStart(unsigned contour_height_scale) noexcept;

#ifdef ENABLE_OPENGL
  void UploadHeightTexture() noexcept;
  void AdvanceHeightOrigin() noexcept;
  void UploadHeightRect(unsigned x, unsigned y,
                        unsigned w, unsigned h) noexcept;
  void UploadRampTexture() noexcept;
  bool ScrollMap(const RasterMap &map, const GeoBounds &desired,
                 UnsignedPoint2D matrix_size) noexcept;
  void MarkShadeFull() noexcept;
  void MarkShadeRect(unsigned x, unsigned y,
                     unsigned w, unsigned h) noexcept;
  void BakeShade() const noexcept;
  void DrawHillshade(const WindowProjection &projection,
                     float alpha) const noexcept;
#endif
};
