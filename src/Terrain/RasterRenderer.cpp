// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Terrain/RasterRenderer.hpp"
#include "Terrain/RasterMap.hpp"
#include "Math/Angle.hpp"
#include "Math/Constants.hpp"
#include "Screen/Layout.hpp"
#include "Asset.hpp"
#include "ui/canvas/Ramp.hpp"
#include "ui/canvas/Color.hpp"
#include "ui/canvas/RawBitmap.hpp"
#include "Renderer/GeoBitmapRenderer.hpp"
#include "Projection/WindowProjection.hpp"
#include "ui/event/Idle.hpp"
#include "Hardware/CPU.hpp"
#include "LogFile.hpp"

#ifdef ENABLE_OPENGL
#include "ui/canvas/opengl/Globals.hpp"
#include "ui/canvas/opengl/ConstantAlpha.hpp"
#include "ui/canvas/opengl/Scope.hpp"
#include "ui/canvas/opengl/Texture.hpp"
#include "ui/canvas/opengl/Shaders.hpp"
#include "ui/canvas/opengl/Program.hpp"
#include "ui/canvas/opengl/Attribute.hpp"
#include "ui/canvas/opengl/VertexPointer.hpp"
#include "ui/canvas/opengl/FrameBuffer.hpp"
#include "ui/dim/BulkPoint.hpp"
#include <glm/gtc/matrix_transform.hpp>
#endif

#include <algorithm> // for std::clamp()
#include <cmath>
#include <cstdlib>
#ifdef ENABLE_OPENGL
#include <bit>
#endif
#include <cassert>
#include <cstdint>

/**
 * Constants for terrain rendering thresholds and quantisation limits.
 * These values were introduced in commit df6c73466b to replace magic numbers.
 */
static constexpr double PIXEL_SIZE_NORMAL_THRESHOLD = 3000.0;
static constexpr double PIXEL_SIZE_LOW_ZOOM_THRESHOLD = 20000.0;
/* One cell past this is a cliff and the ramp goes grey. */
static constexpr double SLOPE_REFERENCE_METERS = 180.0;
static constexpr double ZOOM_FACTOR_DIVISOR = 4250.0;
static constexpr unsigned MAX_QUANTISATION_NEAR = 25;
static constexpr unsigned MAX_QUANTISATION_LOW_ZOOM = 40;
static constexpr double BOUNDS_SCALE_FACTOR = 1.5;

/* Ground covered by one pen pixel.  pixel_size is one matrix
   cell: one pen pixel on OpenGL, two framebuffer pixels on the
   memory canvas, where the cell is not updated. */
[[gnu::const]]
static double
PenPixelMeters(double pixel_size,
               unsigned quantisation_pixels) noexcept
{
  const unsigned pen = std::max(1u, Layout::ScalePenWidth(1));
  const unsigned cell = std::max(1u, quantisation_pixels);
  return pixel_size * double(pen) / double(cell);
}

/* Past 180 m per pen pixel, keep that pixel's slope scale.
   The factor stays in matrix-cell metres. */
[[gnu::const]]
static unsigned
SlopeHeightFactor(double pixel_size, unsigned quantisation_pixels,
                  unsigned q) noexcept
{
  const unsigned hsf = std::max(1u, static_cast<unsigned>(pixel_size));
  if (PenPixelMeters(pixel_size, quantisation_pixels) >
      SLOPE_REFERENCE_METERS) {
    const unsigned pen = std::max(1u, Layout::ScalePenWidth(1));
    const unsigned cell = std::max(1u, quantisation_pixels);
    const unsigned cap = std::max(1u, static_cast<unsigned>(
      SLOPE_REFERENCE_METERS * double(cell) / double(pen)));
    return std::min(hsf, cap);
  }

  const unsigned qq = std::max(1u, q);
  return std::min(hsf, std::max(1u, 8192u / (qq * qq)));
}

/** Keep slope neighbour sampling inside the height matrix. */
static void
ClampQuantisationEffectiveToMatrix(unsigned &quantisation_effective,
                                     UnsignedPoint2D matrix_size) noexcept
{
  if (quantisation_effective == 0)
    return;

  if (matrix_size.x <= 1 || matrix_size.y <= 1) {
    quantisation_effective = 0;
    return;
  }

  const unsigned max_step =
    std::min(matrix_size.x - 1, matrix_size.y - 1);
  if (quantisation_effective > max_step)
    quantisation_effective = max_step;
}

[[gnu::const]]
static unsigned
SafeMinusStep(unsigned pos, unsigned step) noexcept
{
  return std::min(step, pos);
}

[[gnu::const]]
static unsigned
SafePlusStep(unsigned pos, unsigned size, unsigned step) noexcept
{
  if (size <= 1 || pos >= size - 1)
    return 0;

  return std::min(step, size - 1 - pos);
}

/**
 * Interpolate between x and y with i/128, i.e. i/(1 << 7).
 *
 * i must be below or equal to 128.
 */
static constexpr unsigned
MIX(unsigned x, unsigned y, unsigned i) noexcept
{
  return (x * i + y * ((1 << 7) - i)) >> 7;
}

/**
 * Shade one colour.  @p illum -64 is a contour (50% brown), below 0
 * is shadow (up to 50% dark blue), above 0 is highlight (up to 25%
 * yellow).  @p a is kept, so the opaque and translucent ramps share
 * this mix.
 */
static constexpr RawColor
TerrainShading(int illum, uint8_t r, uint8_t g, uint8_t b,
               uint8_t a = 0xff) noexcept
{
  if (illum == -64) {
    // brown color mixed in for contours
    return RawColor(MIX(100, r, 64),
                    MIX(70, g, 64),
                    MIX(26, b, 64),
                    a);
  } else if (illum < 0) {
    // shadow to blue
    int x = std::min(63, -illum);
    return RawColor(MIX(0, r, x),
                    MIX(0, g, x),
                    MIX(32, b, x),
                    a);
  } else if (illum > 0) {
    // highlight to yellow
    int x = std::min(32, illum / 2);
    return RawColor(MIX(255, r, x),
                    MIX(255, g, x),
                    MIX(196, b, x),
                    a);
  } else
    return RawColor(r, g, b, a);
}

static constexpr unsigned
ContourInterval(unsigned h, unsigned contour_height_scale) noexcept
{
  return std::min(254u, h >> contour_height_scale);
}

[[gnu::const]]
static unsigned
ContourInterval(const TerrainHeight h, const unsigned contour_height_scale)
{
  if (h.IsSpecial()) [[unlikely]]
    return 0;

  if (h.GetValue() <= 0)
    return 0;

  return ContourInterval(h.GetValue(), contour_height_scale);
}

struct ColumnContourPending {
  unsigned until_row;
  RawColor color;
};

/**
 * Apply centered contour thickness expansion for a contour pixel.
 * Paints immediately into already-rendered pixels (above and left),
 * and sets deferred pending state for not-yet-rendered pixels (below
 * and right).
 *
 * @param tl top/left extend: contour_thickness / 2
 * @param br bottom/right extend: (contour_thickness - 1) / 2
 */
static inline void
ApplyContourExpansion(RawColor *p,
                      ptrdiff_t row_stride,
                      unsigned col, unsigned row,
                      unsigned width,
                      unsigned tl, unsigned br,
                      RawColor contour_color,
                      ColumnContourPending *pending) noexcept
{
  // Immediate: top-left block (current pixel + above and left)
  for (unsigned r = 0; r <= tl && r <= row; ++r)
    for (unsigned c = 0; c <= tl && c <= col; ++c)
      *(p - c - ptrdiff_t(r) * row_stride) = contour_color;

  if (br > 0) {
    // Immediate: top-right block (above current row, right of col)
    for (unsigned r = 1; r <= tl && r <= row; ++r)
      for (unsigned c = 1; c <= br && col + c < width; ++c)
        *(p + c - ptrdiff_t(r) * row_stride) = contour_color;

    // Deferred: pending for bottom portion and right side of
    // current row.
    const unsigned target_row = row + br;
    const unsigned col_start = col >= tl ? col - tl : 0;
    const unsigned col_end = std::min(col + br, width - 1);
    for (unsigned cx = col_start; cx <= col_end; ++cx)
      if (target_row > pending[cx].until_row) {
        pending[cx].until_row = target_row;
        pending[cx].color = contour_color;
      }
  }
}

RasterRenderer::RasterRenderer() noexcept = default;

RasterRenderer::~RasterRenderer() noexcept
{
  delete[] color_table;
  delete image;
  delete[] contour_column_base;
  delete[] contour_pending;
}

#ifdef ENABLE_OPENGL

[[gnu::pure]]
static unsigned
GetQuantisation() noexcept
{
  /* E-paper keeps every swapped frame, so the coarse facets must
     never appear. */
  if (HasEPaper())
    return 1;

  /* One shaded sample per pen pixel (one pixel at 80 dpi). That
     is the same length on the glass at any dpi. A fast host stays
     there, the same way it used to skip the idle ladder. A slow
     host may go coarser while the finger is down, then return. */
  const unsigned eye = Layout::ScalePenWidth(1);
  if (!IsSlowCPU())
    return eye;

  if (IsUserIdle(1500))
    return eye;
  else if (IsUserIdle(750))
    /* reduced terrain resolution when the user has interacted with
       XCSoar recently */
    return std::max(eye, 2u);
  else
    /* the user is actively operating XCSoar: reduce UI latency */
    return std::max(eye, Layout::FastScale(2u));
}

bool
RasterRenderer::UpdateQuantisation() noexcept
{
  if (fixed_quantisation)
    /* value was set explicitly via SetQuantisationPixels();
       don't let the idle-based heuristic overwrite it */
    return quantisation_pixels < last_quantisation_pixels;

  quantisation_pixels = std::max(GetQuantisation(), min_quantisation_pixels);
  return quantisation_pixels < last_quantisation_pixels;
}

#endif

#ifdef ENABLE_OPENGL

bool
RasterRenderer::ScrollMap(const RasterMap &map, const GeoBounds &desired,
                         UnsignedPoint2D matrix_size) noexcept
{
  if (!bounds.IsValid() || height_matrix.GetSize() != matrix_size)
    return false;

  const unsigned width = matrix_size.x;
  const unsigned height = matrix_size.y;
  if (width < 2 || height < 2)
    return false;

  /* Same spacing as Fill(): columns inclusive, rows span/N. */
  const double dlon = bounds.GetWidth().Degrees() / double(width - 1);
  const double dlat = bounds.GetHeight().Degrees() / height;
  if (!(dlon > 0) || !(dlat > 0))
    return false;

  if (std::fabs(desired.GetWidth().Degrees() - bounds.GetWidth().Degrees())
      > dlon * 0.5 ||
      std::fabs(desired.GetHeight().Degrees() - bounds.GetHeight().Degrees())
      > dlat * 0.5)
    return false;

  const int east = (int)std::lround(
    (desired.GetWest() - bounds.GetWest()).Degrees() / dlon);
  const int north = (int)std::lround(
    (desired.GetNorth() - bounds.GetNorth()).Degrees() / dlat);

  if (east == 0 && north == 0) {
    height_matrix_changed = false;
#ifdef STOP_WATCH
    LogFmt("Terrain slide 0 0 of {}x{}", width, height);
#endif
    return true;
  }

  /* A shift of a whole grid or more shares no samples.  Anything
     smaller, including more than half, keeps the overlap and
     fills only the new strip. */
  if (std::abs(east) >= (int)width ||
      std::abs(north) >= (int)height)
    return false;

#ifdef STOP_WATCH
  LogFmt("Terrain slide {} {} of {}x{}", east, north, width, height);
#endif

  const Angle new_west = bounds.GetWest() +
    Angle::Degrees(dlon * east);
  const Angle new_north = bounds.GetNorth() +
    Angle::Degrees(dlat * north);
  bounds = GeoBounds(GeoPoint(new_west, new_north),
                     GeoPoint(new_west + bounds.GetWidth(),
                              new_north - bounds.GetHeight()));

  height_matrix.Scroll(east, north);
  last_quantisation_pixels = quantisation_pixels;

  /* Texels that are still valid stay in the texture.  The origin
     moves with this scroll; only the vacated edge is uploaded. */
  unsigned row_y = 0, row_h = 0;
  if (north > 0) {
    row_y = 0;
    row_h = unsigned(north);
  } else if (north < 0) {
    row_h = unsigned(-north);
    row_y = height - row_h;
  }
  if (row_h > 0)
    height_matrix.FillRect(map, bounds, 0, row_y, width, row_h, true);

  unsigned col_x = 0, col_w = 0;
  if (east > 0) {
    col_w = unsigned(east);
    col_x = width - col_w;
    if (col_w < 2 && col_x > 0) {
      --col_x;
      ++col_w;
    }
  } else if (east < 0) {
    col_x = 0;
    col_w = unsigned(-east);
    if (col_w < 2 && col_w < width)
      ++col_w;
  }

  unsigned col_y = 0;
  unsigned col_h = height;
  if (north > 0) {
    col_y = unsigned(north);
    col_h = height - col_y;
  } else if (north < 0) {
    col_h = height - unsigned(-north);
  }
  if (col_w >= 2 && col_h > 0)
    height_matrix.FillRect(map, bounds,
                           col_x, col_y, col_w, col_h, true);

  height_scroll_east = east;
  height_scroll_north = north;
  dirty_row_y = row_y;
  dirty_row_h = row_h;
  dirty_col_x = col_x;
  dirty_col_w = col_w >= 2 ? col_w : 0;
  height_scrolled = true;

  height_matrix_changed = true;
  return true;
}

#endif

void
RasterRenderer::ScanMap(const RasterMap &map,
                        const WindowProjection &projection,
                        bool force_full) noexcept
{
  // GeoPoint corresponding to the MapWindow center
  GeoPoint center = projection.ScreenToGeo(projection.GetScreenCenter());

  // Geographical edge length of one height matrix cell in meters
  if (quantisation_pixels < 1)
    quantisation_pixels = 1;

  pixel_size = quantisation_pixels / projection.GetScale();

  // set resolution

  if (pixel_size < PIXEL_SIZE_NORMAL_THRESHOLD) {
    // Data point size of the (terrain) map in meters multiplied by 256
    auto map_pixel_size = map.PixelDistance(center, 1);

    // How many screen pixels does one data point stretch?
    auto q = map_pixel_size / pixel_size;

    /* round down to reduce slope shading artefacts (caused by
       RasterBuffer interpolation) */
    quantisation_effective = std::max(1, (int)q);

    /* when zoomed in very near, use a large fixed area for slope
       calculation to ensure terrain shading still works */
    const unsigned max_quantisation_near = Layout::FastScale(MAX_QUANTISATION_NEAR);
    if (quantisation_effective > max_quantisation_near)
      quantisation_effective = max_quantisation_near;

  } else if (pixel_size < PIXEL_SIZE_LOW_ZOOM_THRESHOLD) {
    auto map_pixel_size = map.PixelDistance(center, 1);
    auto q = map_pixel_size / pixel_size;

    /* At low zoom levels (3000-20000m pixel size), use adaptive coarse
       quantisation instead of completely disabling shading. Scale
       quantisation based on pixel_size: at 3000m use calculated q
       (transition from normal mode), at 20000m use ~4x coarser
       quantisation for better performance */
    const double zoom_factor = 1.0 + (pixel_size - PIXEL_SIZE_NORMAL_THRESHOLD) / ZOOM_FACTOR_DIVISOR;
    quantisation_effective = std::max(1, (int)(q * zoom_factor));

    /* Cap at reasonable maximum to avoid artifacts and maintain
       performance. Higher cap than normal mode since we're at low zoom */
    const unsigned max_quantisation_low_zoom = Layout::FastScale(MAX_QUANTISATION_LOW_ZOOM);
    if (quantisation_effective > max_quantisation_low_zoom)
      quantisation_effective = max_quantisation_low_zoom;

  } else {
    /* disable slope shading when zoomed out extremely far (pixel_size >= 20000m)
       as terrain features become too small to be meaningful and performance
       would suffer with reasonable quantisation */
    quantisation_effective = 0;
  }

  /* Shade across a few pen pixels, not the one-cell cliff. */
  if (quantisation_effective > 0 && quantisation_pixels > 0) {
    const double pen_meters =
      PenPixelMeters(pixel_size, quantisation_pixels);
    if (pen_meters > SLOPE_REFERENCE_METERS) {
      const unsigned pen = std::max(1u, Layout::ScalePenWidth(1));
      const unsigned cell = std::max(1u, quantisation_pixels);
      const unsigned pen_steps = std::clamp(
        static_cast<unsigned>(pen_meters / 40.0), 2u, 8u);
      const unsigned facet = std::max(1u, pen_steps * pen / cell);
      if (facet > quantisation_effective)
        quantisation_effective = facet;
    }
  }

#ifdef ENABLE_OPENGL
  height_scrolled = false;
  dirty_row_h = 0;
  dirty_col_w = 0;

  GeoBounds desired =
    projection.GetScreenBounds().Scale(BOUNDS_SCALE_FACTOR);
  if (!desired.IntersectWith(map.GetBounds())) {
    height_matrix_changed = false;
    quantisation_effective = 0;
    return;
  }

  UnsignedPoint2D matrix_size =
    (UnsignedPoint2D)projection.GetScreenSize()
    * static_cast<unsigned>(BOUNDS_SCALE_FACTOR * 128.0f + 0.5f)
    / quantisation_pixels / 128;
  if (matrix_size.x == 0 || matrix_size.y == 0) {
    height_matrix_changed = false;
    quantisation_effective = 0;
    return;
  }

  /* VC4 (and other GLES2 GPUs) reject textures larger than
     GL_MAX_TEXTURE_SIZE (often 2048).  q=1 at 1080p with
     BOUNDS_SCALE_FACTOR can request ~2880 wide → GL_INVALID_VALUE
     on TexSubImage and a black map. */
  const unsigned max_texture = OpenGL::max_texture_size > 0
    ? OpenGL::max_texture_size
    : OpenGL::DEFAULT_MAX_TEXTURE_SIZE;
  if (matrix_size.x > max_texture || matrix_size.y > max_texture) {
    const double scale = std::min(double(max_texture) / matrix_size.x,
                                  double(max_texture) / matrix_size.y);
    const unsigned clamped_x =
      std::max(1u, unsigned(matrix_size.x * scale));
    const unsigned clamped_y =
      std::max(1u, unsigned(matrix_size.y * scale));
    LogFmt("Terrain: clamp matrix {}x{} -> {}x{} (max texture {})",
           matrix_size.x, matrix_size.y, clamped_x, clamped_y,
           max_texture);
    matrix_size = {clamped_x, clamped_y};
  }

  if (!force_full && ScrollMap(map, desired, matrix_size))
    return;

  /* Longitude is scaled by the cosine of latitude, so a north or
     south pan changes the projected width by more than half a
     cell and ScrollMap refuses.  The screen is still inside this
     grid; the shader samples it by lat/lon.  A real zoom, where
     the grid is more than twice the screen, still fills. */
  const GeoBounds &screen = projection.GetScreenBounds();
  if (!force_full && bounds.IsValid() &&
      height_matrix.GetSize() == matrix_size &&
      matrix_size.x >= 2 && matrix_size.y >= 2 &&
      bounds.IsInside(screen) &&
      bounds.GetWidth().Native() <=
        2 * screen.GetWidth().Native() &&
      bounds.GetHeight().Native() <=
        2 * screen.GetHeight().Native()) {
    height_matrix_changed = false;
#ifdef STOP_WATCH
    LogFmt("Terrain keep {}x{}", matrix_size.x, matrix_size.y);
#endif
    return;
  }

#ifdef STOP_WATCH
  {
    const char *why = "new";
    if (force_full)
      why = "tiles";
    else if (bounds.IsValid() &&
             height_matrix.GetSize() == matrix_size &&
             matrix_size.x >= 2 && matrix_size.y >= 2) {
      const double dlon =
        bounds.GetWidth().Degrees() / double(matrix_size.x - 1);
      const double dlat =
        bounds.GetHeight().Degrees() / matrix_size.y;
      const bool scale =
        std::fabs(desired.GetWidth().Degrees() -
                  bounds.GetWidth().Degrees()) > dlon * 0.5 ||
        std::fabs(desired.GetHeight().Degrees() -
                  bounds.GetHeight().Degrees()) > dlat * 0.5;
      why = scale ? "scale" : "pan";
    } else if (bounds.IsValid())
      why = "scale";
    LogFmt("Terrain fill {} {}x{}", why, matrix_size.x, matrix_size.y);
  }
#endif

  bounds = desired;
  height_matrix_changed = true;
  height_matrix.Fill(map, bounds, matrix_size, true);

  ClampQuantisationEffectiveToMatrix(quantisation_effective,
                                     height_matrix.GetSize());

  last_quantisation_pixels = quantisation_pixels;
#else
  (void)force_full;
#ifdef STOP_WATCH
  LogFmt("Terrain fill");
#endif
  height_matrix.Fill(map, projection, quantisation_pixels, true);

  ClampQuantisationEffectiveToMatrix(quantisation_effective,
                                     height_matrix.GetSize());
#endif
}

void
RasterRenderer::FillGradient(UnsignedPoint2D size,
                             int16_t min_h, int16_t max_h,
                             bool vertical) noexcept
{
  height_matrix.FillGradient(size, min_h, max_h, vertical);
  quantisation_effective = 1;
}

struct ContourSpan {
  unsigned height_scale;
  unsigned divisor;
  unsigned thickness;
};

static ContourSpan
MakeContourSpan(unsigned contour_spacing,
                unsigned quantisation_pixels) noexcept
{
  if (contour_spacing == 0)
    return {16, 0, 1};

  unsigned s = 0;
  while ((1u << s) < contour_spacing)
    ++s;

  const unsigned q = std::max(1u, quantisation_pixels);
  const unsigned thickness = s >= 16
    ? 1u
    : std::max(1u, Layout::ScalePenWidth(768u) / (q * 1024u));
  return {s, s >= 16 ? 0u : (1u << s), thickness};
}

void
RasterRenderer::GenerateImage(bool do_shading,
                              unsigned height_scale,
                              int contrast, int brightness,
                              const Angle sunazimuth,
                              unsigned contour_spacing) noexcept
{
  /* At extreme zoom out, slope and contours are noise.  The
     colour ramp stays. */
  ClampQuantisationEffectiveToMatrix(quantisation_effective,
                                     height_matrix.GetSize());
  const bool far_zoom = quantisation_effective == 0;
  if (far_zoom) {
    do_shading = false;
    contour_spacing = 0;
  }

  /* scale 16 and divisor 0: no contours. Thickness aims for
     0.75 of one 80 dpi pixel. */
  const ContourSpan contour =
    MakeContourSpan(contour_spacing, quantisation_pixels);
  const unsigned contour_height_scale = contour.height_scale;
  contour_thickness = contour.thickness;
#ifdef ENABLE_OPENGL
  contour_div_for_draw = contour.divisor;
  height_scale_for_draw = height_scale;
  shading_for_draw = do_shading;
  {
    const unsigned q = std::max(1u, quantisation_effective);
    height_slope_factor_for_draw =
      SlopeHeightFactor(pixel_size, quantisation_pixels, q);
  }

  /* Opaque terrain, shaded or the far-zoom ramp, is drawn in
     the shader.  A translucent weather ramp and a missing
     shader stay on the CPU bitmap. */
  if (!use_cpu_hillshade &&
      (do_shading || far_zoom) &&
      OpenGL::hillshade_shader != nullptr &&
      !has_alpha &&
      height_matrix.GetSize().x > 0 && height_matrix.GetSize().y > 0) {
    UploadHeightTexture();
    UploadRampTexture();
    shader_hillshade = true;
    return;
  }

  shader_hillshade = false;
#endif

  if (image == nullptr ||
      height_matrix.GetSize().x > image->GetSize().width ||
      height_matrix.GetSize().y > image->GetSize().height) {
    delete image;
    image = new RawBitmap(PixelSize{height_matrix.GetSize()});

    delete[] contour_column_base;
    contour_column_base = new unsigned char[height_matrix.GetSize().x];

    delete[] contour_pending;
    contour_pending =
      new ColumnContourPending[height_matrix.GetSize().x];
  }

  if (do_shading)
    GenerateSlopeImage(height_scale, contrast, brightness,
                       sunazimuth, contour_height_scale);
  else {
    ContourStart(contour_height_scale);
    GenerateUnshadedImage(height_scale, contour_height_scale);
  }

  image->SetDirty();
}

void
RasterRenderer::GenerateUnshadedImage(const unsigned height_scale,
                                      const unsigned contour_height_scale) noexcept
{
  const auto *src = height_matrix.GetData();
  const RawColor *oColorBuf = color_table + 64 * 256;
  RawColor *dest = image->GetTopRow();
  const ptrdiff_t row_stride =
    image->GetNextRow(dest) - dest;
  const unsigned matrix_width = height_matrix.GetSize().x;
  const unsigned contour_tl = contour_thickness / 2;
  const unsigned contour_br = (contour_thickness - 1) / 2;

  for (unsigned y = height_matrix.GetSize().y; y > 0; --y) {
    RawColor *p = dest;
    dest = image->GetNextRow(dest);

    const unsigned current_row =
      height_matrix.GetSize().y - y;

    unsigned contour_row_base = ContourInterval(*src, contour_height_scale);
    unsigned char *contour_this_column_base = contour_column_base;

    for (unsigned x = matrix_width; x > 0; --x) {
      const auto e = *src++;
      const unsigned col = matrix_width - x;

      // Check if pixel is claimed by a prior contour expansion
      if (contour_br > 0 &&
          contour_pending[col].until_row > 0 &&
          current_row <= contour_pending[col].until_row)
        [[unlikely]] {
        *p++ = contour_pending[col].color;
        if (!e.IsSpecial()) {
          const unsigned ci = ContourInterval(
            std::max(0, (int)e.GetValue()),
            contour_height_scale);
          *contour_this_column_base =
            contour_row_base = ci;
        }
        contour_this_column_base++;
        continue;
      }

      if (!e.IsSpecial()) [[likely]] {
        unsigned h = std::max(0, (int)e.GetValue());

        const unsigned contour_interval =
          ContourInterval(h, contour_height_scale);

        h = std::min(254u, h >> height_scale);
        if (contour_interval != contour_row_base ||
            contour_interval != *contour_this_column_base) [[unlikely]] {
          const RawColor contour_color =
            oColorBuf[(int)h - 64 * 256];

          if (contour_thickness > 1)
            ApplyContourExpansion(
              p, row_stride,
              col, current_row, matrix_width,
              contour_tl, contour_br,
              contour_color, contour_pending);
          else
            *p = contour_color;

          ++p;
          *contour_this_column_base = contour_row_base = contour_interval;
        } else {
          *p++ = oColorBuf[h];
        }
      } else if (e.IsWater()) {
        // we're in the water, so look up the color for water
        *p++ = oColorBuf[255];
      } else {
        /* outside the terrain file bounds */
        *p++ = oColorBuf[255];
      }
      contour_this_column_base++;

    }
  }
}

/**
 * Clip the difference between two adjacent terrain height values to
 * sane bounds.  This works around integer overflows in the
 * GenerateSlopeImage() formula when the map file is broken, avoiding
 * the sqrt() call with a negative argument.
 */
static constexpr int
ClipHeightDelta(int d) noexcept
{
  return std::clamp(d, -512, 512);
}

static constexpr int
ClipHeightDelta(TerrainHeight a, TerrainHeight b) noexcept
{
  return ClipHeightDelta(a.GetValue() - b.GetValue());
}

void
RasterRenderer::GenerateSlopeImage(unsigned height_scale,
                                   int contrast,
                                   const int sx, const int sy, const int sz,
                                   const unsigned contour_height_scale,
                                   unsigned y0, unsigned y1,
                                   unsigned x0, unsigned x1) noexcept
{
  const UnsignedPoint2D matrix_size = height_matrix.GetSize();
  ClampQuantisationEffectiveToMatrix(quantisation_effective, matrix_size);
  if (quantisation_effective == 0)
    return;

  if (y0 > matrix_size.y)
    y0 = matrix_size.y;
  if (y1 > matrix_size.y)
    y1 = matrix_size.y;
  if (x0 > matrix_size.x)
    x0 = matrix_size.x;
  if (x1 > matrix_size.x)
    x1 = matrix_size.x;
  if (y0 >= y1 || x0 >= x1 || image == nullptr ||
      contour_column_base == nullptr || contour_pending == nullptr)
    return;

  const unsigned base_y = y0 == 0 ? 0 : y0 - 1;
  const auto *base_row = height_matrix.GetRow(base_y);
  for (unsigned x = x0; x < x1; ++x) {
    contour_column_base[x] =
      ContourInterval(base_row[x], contour_height_scale);
    contour_pending[x] = {};
  }

  const unsigned height_slope_factor =
    SlopeHeightFactor(pixel_size, quantisation_pixels,
                      quantisation_effective);

  const RawColor *oColorBuf = color_table + 64 * 256;

  const ptrdiff_t row_stride = image->GetSize().width;
  const unsigned matrix_width = matrix_size.x;
  const unsigned contour_tl = contour_thickness / 2;
  const unsigned contour_br = (contour_thickness - 1) / 2;

  for (unsigned y = y0; y < y1; ++y) {
    const unsigned row_plus_index =
      SafePlusStep(y, matrix_size.y, quantisation_effective);
    const unsigned row_plus_offset = matrix_size.x * row_plus_index;

    const unsigned row_minus_index =
      SafeMinusStep(y, quantisation_effective);
    const unsigned row_minus_offset = matrix_size.x * row_minus_index;

    const unsigned p31 = row_plus_index + row_minus_index;

    const auto *row = height_matrix.GetRow(y);
    const auto *src = row + x0;
    RawColor *p = image->GetTopRow() + y * row_stride + x0;

    unsigned contour_row_base = x0 == 0
      ? ContourInterval(row[0], contour_height_scale)
      : ContourInterval(row[x0 - 1], contour_height_scale);
    unsigned char *contour_this_column_base = contour_column_base + x0;

    for (unsigned x = x0; x < x1; ++x, ++src) {
      const auto e = *src;

      // Check if pixel is claimed by a prior contour expansion
      if (contour_br > 0 &&
          contour_pending[x].until_row > 0 &&
          y <= contour_pending[x].until_row) [[unlikely]] {
        *p++ = contour_pending[x].color;
        if (!e.IsSpecial()) {
          const unsigned ci = ContourInterval(
            std::max(0, (int)e.GetValue()),
            contour_height_scale);
          *contour_this_column_base =
            contour_row_base = ci;
        }
        contour_this_column_base++;
        continue;
      }

      if (!e.IsSpecial()) [[likely]] {
        unsigned h = std::max(0, (int)e.GetValue());

        const unsigned contour_interval =
          ContourInterval(h, contour_height_scale);

        h = std::min(254u, h >> height_scale);

        const unsigned column_plus_index =
          SafePlusStep(x, matrix_size.x, quantisation_effective);
        const unsigned column_minus_index =
          SafeMinusStep(x, quantisation_effective);

        const auto h_above = src[-(int)row_minus_offset];
        const auto h_below = src[row_plus_offset];
        const auto h_left = src[-(int)column_minus_index];
        const auto h_right = src[column_plus_index];

        if (h_above.IsSpecial() || h_below.IsSpecial() ||
            h_left.IsSpecial() || h_right.IsSpecial()) [[unlikely]] {
          /* some "special" terrain value surrounding us (water or
             invalid), skip slope calculation */
          *p++ = oColorBuf[h];
          contour_this_column_base++;
          continue;
        }

        if (contour_interval != contour_row_base ||
            contour_interval != *contour_this_column_base) [[unlikely]] {

          const RawColor contour_color =
            oColorBuf[int(h) - 64 * 256];

          *contour_this_column_base++ = contour_row_base = contour_interval;

          if (contour_thickness > 1)
            ApplyContourExpansion(
              p, row_stride,
              x, y, matrix_width,
              contour_tl, contour_br,
              contour_color, contour_pending);
          else
            *p = contour_color;

          ++p;
          continue;
        }

        const int p32 = ClipHeightDelta(h_above, h_below);
        const int p22 = ClipHeightDelta(h_right, h_left);

        const unsigned p20 = column_plus_index + column_minus_index;

        const int dd0 = p22 * int(p31);
        const int dd1 = int(p20) * p32;
        const double dd2 = double(p20) * double(p31) *
          double(height_slope_factor);
        const double num =
          dd2 * double(sz) + double(dd0) * double(sx) +
          double(dd1) * double(sy);
        const double square_mag =
          double(dd0) * double(dd0) +
          double(dd1) * double(dd1) +
          dd2 * dd2;
        const double mag = sqrt(square_mag);
        /* this is a workaround for a SIGFPE (division by zero)
           observed by our users on some Android devices (e.g. Nexus
           7), even though we did our best to make sure that the
           integer arithmetics above can't overflow */
        /* TODO: debug this problem and replace this workaround */
        const int sval = int(num / std::max(mag, 1.0));
        const int sindex = (sval - sz) * contrast / 128;
        *p++ = oColorBuf[int(h) + 256 * std::clamp(sindex, -63, 63)];
      } else if (e.IsWater()) {
        // we're in the water, so look up the color for water
        *p++ = oColorBuf[255];
      } else {
        /* outside the terrain file bounds */
        *p++ = oColorBuf[255];
      }
      contour_this_column_base++;

    }
  }
}

static void
SunVector(const Angle sunazimuth, int brightness,
          int &sx, int &sy, int &sz) noexcept
{
  const Angle fudgeelevation = Angle::Degrees(10) +
    Angle::Degrees(80.0 / 255.0) * brightness;

  sx = (int)(255 * fudgeelevation.fastcosine() *
             -sunazimuth.fastsine());
  sy = (int)(255 * fudgeelevation.fastcosine() *
             -sunazimuth.fastcosine());
  sz = (int)(255 * fudgeelevation.fastsine());
}

void
RasterRenderer::GenerateSlopeImage(unsigned height_scale,
                                   int contrast, int brightness,
                                   const Angle sunazimuth,
                                   const unsigned contour_height_scale,
                                   const unsigned y0, const unsigned y1,
                                   const unsigned x0,
                                   const unsigned x1) noexcept
{
  int sx, sy, sz;
  SunVector(sunazimuth, brightness, sx, sy, sz);
  GenerateSlopeImage(height_scale, contrast,
                     sx, sy, sz, contour_height_scale,
                     y0, y1, x0, x1);
}

void
RasterRenderer::PrepareColorTable(const ColorRamp *color_ramp, bool do_water,
                                  unsigned height_scale, int interp_levels) noexcept
{
  has_alpha = false;

  if (color_table == nullptr)
    color_table = new RawColor[256 * 128];

#ifdef ENABLE_OPENGL
  ramp_texture_dirty = true;
#endif

  for (int i = 0; i < 256; i++) {
    for (int mag = -64; mag < 64; mag++) {
      RawColor color;

      if (i == 255) {
        if (do_water) {
          // water colours
          color = RawColor(85, 160, 255);
        } else {
          color = RawColor(255, 255, 255);

          // ColorRampLookup(0, r, g, b,
          // Color_ramp, NUM_COLOR_RAMP_LEVELS, interp_levels);
        }
      } else {
        const RGB8Color color2 =
          ColorRampLookup(i << height_scale, color_ramp,
                          interp_levels);

        color = TerrainShading(mag, color2.Red(), color2.Green(),
                               color2.Blue());
      }

      color_table[i + (mag + 64) * 256] = color;
    }
  }
}

void
RasterRenderer::PrepareColorTableAlpha(const ColorRamp *color_ramp,
                                       bool do_water,
                                       unsigned height_scale,
                                       int interp_levels) noexcept
{
  has_alpha = true;

  if (color_table == nullptr)
    color_table = new RawColor[256 * 128];

#ifdef ENABLE_OPENGL
  ramp_texture_dirty = true;
#endif

  for (int i = 0; i < 256; i++) {
    for (int mag = -64; mag < 64; mag++) {
      RawColor color;

      if (i == 255) {
        if (do_water) {
          // water colours (opaque)
          color = RawColor(85, 160, 255, 0xff);
        } else {
          // fully transparent
          color = RawColor(255, 255, 255, 0x00);
        }
      } else {
        const RGBA8Color color2 =
          ColorRampLookupAlpha(i << height_scale, color_ramp,
                               interp_levels);

        color = TerrainShading(mag, color2.Red(), color2.Green(),
                               color2.Blue(), color2.Alpha());
      }

      color_table[i + (mag + 64) * 256] = color;
    }
  }
}

void
RasterRenderer::ContourStart(const unsigned contour_height_scale) noexcept
{
  // initialise column to first row
  const auto *src = height_matrix.GetData();
  unsigned char *col_base = contour_column_base;
  for (unsigned x = height_matrix.GetSize().x; x > 0; --x)
    *col_base++ = ContourInterval(*src++, contour_height_scale);

  // reset deferred contour expansion state
  std::fill_n(contour_pending, height_matrix.GetSize().x,
              ColumnContourPending{});
}

#ifdef ENABLE_OPENGL

/** Mid-longitude, 1/width, north, 1/height for the hillshade shader. */
static void
SetHillshadeProjection(const WindowProjection &projection,
                       const GeoBounds &bounds) noexcept
{
  const Angle rot = projection.GetScreenAngle();
  const PixelPoint origin = projection.GetScreenOrigin();
  const GeoPoint center = projection.GetGeoLocation();
  const double width = bounds.GetWidth().Radians();
  const double height = bounds.GetHeight().Radians();

  glUniform2f(OpenGL::hillshade_screen_origin,
              GLfloat(origin.x), GLfloat(origin.y));
  glUniform2f(OpenGL::hillshade_screen_rot,
              GLfloat(rot.fastcosine()), GLfloat(rot.fastsine()));
  glUniform1f(OpenGL::hillshade_inv_draw_scale,
              GLfloat(projection.PixelsToAngle(1).Radians()));
  glUniform2f(OpenGL::hillshade_geo_center,
              GLfloat(center.latitude.Radians()),
              GLfloat(center.longitude.Radians()));
  glUniform4f(OpenGL::hillshade_geo_bounds,
              GLfloat(bounds.GetWest().Radians() + width * 0.5),
              GLfloat(width > 0 ? 1.0 / width : 0),
              GLfloat(bounds.GetNorth().Radians()),
              GLfloat(height > 0 ? 1.0 / height : 0));
}

static void
SetHillshadeBlitProjection(const WindowProjection &projection,
                           const GeoBounds &bounds) noexcept
{
  const Angle rot = projection.GetScreenAngle();
  const PixelPoint origin = projection.GetScreenOrigin();
  const GeoPoint center = projection.GetGeoLocation();
  const double width = bounds.GetWidth().Radians();
  const double height = bounds.GetHeight().Radians();

  glUniform2f(OpenGL::hillshade_blit_screen_origin,
              GLfloat(origin.x), GLfloat(origin.y));
  glUniform2f(OpenGL::hillshade_blit_screen_rot,
              GLfloat(rot.fastcosine()), GLfloat(rot.fastsine()));
  glUniform1f(OpenGL::hillshade_blit_inv_draw_scale,
              GLfloat(projection.PixelsToAngle(1).Radians()));
  glUniform2f(OpenGL::hillshade_blit_geo_center,
              GLfloat(center.latitude.Radians()),
              GLfloat(center.longitude.Radians()));
  glUniform4f(OpenGL::hillshade_blit_geo_bounds,
              GLfloat(bounds.GetWest().Radians() + width * 0.5),
              GLfloat(width > 0 ? 1.0 / width : 0),
              GLfloat(bounds.GetNorth().Radians()),
              GLfloat(height > 0 ? 1.0 / height : 0));
}

static void
FillRampRgba(uint8_t *dest, const RawColor *table) noexcept
{
  for (unsigned i = 0; i < 256 * 128; ++i) {
#ifdef GREYSCALE
    const uint8_t y = table[i].value.GetLuminosity();
    *dest++ = y;
    *dest++ = y;
    *dest++ = y;
    *dest++ = 255;
#elif defined(USE_RGB565)
    const uint16_t v = table[i].value.GetNativeValue();
    *dest++ = uint8_t((v >> 8) & 0xf8);
    *dest++ = uint8_t((v >> 3) & 0xfc);
    *dest++ = uint8_t((v << 3) & 0xf8);
    *dest++ = 255;
#else
    *dest++ = table[i].value.Red();
    *dest++ = table[i].value.Green();
    *dest++ = table[i].value.Blue();
    *dest++ = table[i].alpha;
#endif
  }
}

void
RasterRenderer::SetSunFromAzimuth(Angle sunazimuth, int brightness,
                                  int contrast) noexcept
{
  SunVector(sunazimuth, brightness, sun_sx, sun_sy, sun_sz);
  contrast_for_draw = contrast;
}

void
RasterRenderer::SetContourSpacing(unsigned contour_spacing) noexcept
{
  /* Same cutoff as GenerateImage(): far zoom is colour only. */
  if (quantisation_effective == 0)
    contour_spacing = 0;
  const ContourSpan contour =
    MakeContourSpan(contour_spacing, quantisation_pixels);
  contour_thickness = contour.thickness;
  contour_div_for_draw = contour.divisor;
}

void
RasterRenderer::AdvanceHeightOrigin() noexcept
{
  const unsigned width = height_matrix.GetSize().x;
  const unsigned height = height_matrix.GetSize().y;
  if (width == 0 || height == 0)
    return;

  const auto wrap = [](unsigned origin, int delta, unsigned size) {
    int v = int(origin) + delta;
    const int s = int(size);
    v %= s;
    if (v < 0)
      v += s;
    return unsigned(v);
  };

  /* East shifts stored columns to the right.  North shifts stored
     rows toward y = 0, so the origin moves the other way. */
  height_origin_x = wrap(height_origin_x, height_scroll_east, width);
  height_origin_y = wrap(height_origin_y, -height_scroll_north, height);
}

/**
 * Pack little-endian heights as RGBA: R low byte, G high byte.
 * GLES 2 and GLES 3 both sample that.  Luminance-alpha does not.
 */
static void
PackHeightRgba(uint8_t *dest, const TerrainHeight *src,
               unsigned src_width, unsigned x, unsigned y,
               unsigned w, unsigned h) noexcept
{
  for (unsigned row = 0; row < h; ++row) {
    const TerrainHeight *sample = src + (y + row) * src_width + x;
    for (unsigned col = 0; col < w; ++col) {
      const uint16_t v = static_cast<uint16_t>(sample[col].GetValue());
      *dest++ = uint8_t(v);
      *dest++ = uint8_t(v >> 8);
      *dest++ = 0;
      *dest++ = 255;
    }
  }
}

void
RasterRenderer::UploadHeightRect(unsigned x, unsigned y,
                                unsigned w, unsigned h) noexcept
{
  const unsigned width = height_matrix.GetSize().x;
  const unsigned height = height_matrix.GetSize().y;
  if (w == 0 || h == 0 || width == 0 || height == 0)
    return;

  const unsigned gx = (x + height_origin_x) % width;
  const unsigned gy = (y + height_origin_y) % height;
  const unsigned w0 = std::min(w, width - gx);
  const unsigned h0 = std::min(h, height - gy);
  const auto *src = height_matrix.GetData();

  const auto piece = [&](unsigned cx, unsigned cy,
                         unsigned pw, unsigned ph,
                         unsigned dx, unsigned dy) {
    if (pw == 0 || ph == 0)
      return;

    height_upload.GrowDiscard(std::size_t(pw) * ph * 4);
    PackHeightRgba(height_upload.data(), src, width, cx, cy, pw, ph);

    glTexSubImage2D(GL_TEXTURE_2D, 0, GLint(dx), GLint(dy),
                    GLsizei(pw), GLsizei(ph),
                    GL_RGBA, GL_UNSIGNED_BYTE, height_upload.data());
    MarkShadeRect(dx, dy, pw, ph);
  };

  piece(x, y, w0, h0, gx, gy);
  piece(x + w0, y, w - w0, h0, 0, gy);
  piece(x, y + h0, w0, h - h0, gx, 0);
  piece(x + w0, y + h0, w - w0, h - h0, 0, 0);
}

void
RasterRenderer::UploadHeightTexture() noexcept
{
  const auto sz = height_matrix.GetSize();
  const PixelSize ps{int(sz.x), int(sz.y)};

  /* Shader reads R then G as little-endian int16. */
  static_assert(std::endian::native == std::endian::little);
  static_assert(sizeof(TerrainHeight) == 2);

  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

  const bool reuse = height_texture != nullptr &&
                     height_texture->GetSize() == ps;
  const bool edge = height_scrolled &&
                    (dirty_row_h > 0 || dirty_col_w > 0);
  height_scrolled = false;

  if (!reuse) {
    height_upload.GrowDiscard(std::size_t(sz.x) * sz.y * 4);
    PackHeightRgba(height_upload.data(), height_matrix.GetData(),
                   sz.x, 0, 0, sz.x, sz.y);
    height_texture = std::make_unique<GLTexture>(GL_RGBA, ps,
                                                 GL_RGBA, GL_UNSIGNED_BYTE,
                                                 height_upload.data());
    height_origin_x = 0;
    height_origin_y = 0;
    MarkShadeFull();
  } else if (edge) {
    const unsigned row_y = dirty_row_y;
    const unsigned row_h = dirty_row_h;
    const unsigned col_x = dirty_col_x;
    const unsigned col_w = dirty_col_w;
    AdvanceHeightOrigin();
    height_texture->Bind();
    if (row_h > 0)
      UploadHeightRect(0, row_y, unsigned(sz.x), row_h);
    if (col_w > 0)
      UploadHeightRect(col_x, 0, col_w, unsigned(sz.y));
  } else {
    height_origin_x = 0;
    height_origin_y = 0;
    height_upload.GrowDiscard(std::size_t(sz.x) * sz.y * 4);
    PackHeightRgba(height_upload.data(), height_matrix.GetData(),
                   sz.x, 0, 0, sz.x, sz.y);
    height_texture->Bind();
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ps.width, ps.height,
                    GL_RGBA, GL_UNSIGNED_BYTE, height_upload.data());
    MarkShadeFull();
  }

  height_texture->Bind();
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

void
RasterRenderer::UploadRampTexture() noexcept
{
  assert(color_table != nullptr);

  if (ramp_texture != nullptr && !ramp_texture_dirty)
    return;

  constexpr unsigned n = 256 * 128 * 4;
  if (ramp_rgba == nullptr)
    ramp_rgba = std::make_unique<uint8_t[]>(n);

  FillRampRgba(ramp_rgba.get(), color_table);

  constexpr PixelSize ramp_size{256, 128};

  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

  if (ramp_texture == nullptr) {
    ramp_texture = std::make_unique<GLTexture>(GL_RGBA, ramp_size,
                                               GL_RGBA, GL_UNSIGNED_BYTE,
                                               ramp_rgba.get());
  } else {
    ramp_texture->Bind();
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                    ramp_size.width, ramp_size.height,
                    GL_RGBA, GL_UNSIGNED_BYTE, ramp_rgba.get());
  }

  ramp_texture->Bind();
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  ramp_texture_dirty = false;
  ++ramp_epoch;
}

void
RasterRenderer::MarkShadeFull() noexcept
{
  shade_full = true;
  n_shade_rects = 0;
}

void
RasterRenderer::MarkShadeRect(unsigned x, unsigned y,
                             unsigned w, unsigned h) noexcept
{
  if (w == 0 || h == 0 || shade_full)
    return;

  if (n_shade_rects == MAX_SHADE_RECTS) {
    MarkShadeFull();
    return;
  }

  shade_rects[n_shade_rects++] = {x, y, w, h};
}

void
RasterRenderer::BakeShade() const noexcept
{
  if (bake_unsupported || height_texture == nullptr ||
      ramp_texture == nullptr || OpenGL::hillshade_shader == nullptr ||
      OpenGL::hillshade_blit_shader == nullptr)
    return;

  const auto matrix_size = height_matrix.GetSize();
  if (matrix_size.x == 0 || matrix_size.y == 0)
    return;

  const ShadeKey key{
    sun_sx, sun_sy, sun_sz, contrast_for_draw,
    height_scale_for_draw,
    std::max(1u, quantisation_effective),
    contour_div_for_draw, contour_thickness, ramp_epoch,
    float(height_slope_factor_for_draw),
    shading_for_draw,
  };
  const bool key_changed = !baked_valid || !(key == baked_key);
  if (!key_changed && !shade_full && n_shade_rects == 0)
    return;

  const PixelSize ps{int(matrix_size.x), int(matrix_size.y)};
  if (shade_texture == nullptr || shade_texture->GetSize() != ps) {
    shade_texture = std::make_unique<GLTexture>(GL_RGBA, ps,
                                                GL_RGBA, GL_UNSIGNED_BYTE);
    shade_texture->Bind();
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    shade_full = true;
    baked_valid = false;
  }
  if (shade_fbo == nullptr)
    shade_fbo = std::make_unique<GLFrameBuffer>();

  const PixelSize allocated = shade_texture->GetAllocatedSize();

  GLint saved_viewport[4];
  glGetIntegerv(GL_VIEWPORT, saved_viewport);
  const glm::mat4 saved_projection = OpenGL::projection_matrix;
  const PixelPoint saved_translate = OpenGL::translate;
  const UnsignedPoint2D saved_viewport_size = OpenGL::viewport_size;
  const GLboolean saved_scissor = glIsEnabled(GL_SCISSOR_TEST);
  const GLboolean saved_blend = glIsEnabled(GL_BLEND);
  if (saved_scissor)
    glDisable(GL_SCISSOR_TEST);
  if (saved_blend)
    glDisable(GL_BLEND);

  const auto restore = [&]() noexcept {
    GLFrameBuffer::Unbind();
    glViewport(saved_viewport[0], saved_viewport[1],
               saved_viewport[2], saved_viewport[3]);
    OpenGL::projection_matrix = saved_projection;
    OpenGL::translate = saved_translate;
    OpenGL::viewport_size = saved_viewport_size;
    OpenGL::UpdateShaderProjectionMatrix();
    OpenGL::UpdateShaderTranslate();
    if (saved_scissor)
      glEnable(GL_SCISSOR_TEST);
    if (saved_blend)
      glEnable(GL_BLEND);
    OpenGL::hillshade_shader->Use();
    glUniform1f(OpenGL::hillshade_bake_uv, 0.f);
  };

  /* The shade texture may still be bound from the previous blit.
     A texture cannot be sampled and attached at the same time. */
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, 0);
  shade_fbo->Bind();
  shade_texture->AttachFramebuffer(FBO::COLOR_ATTACHMENT0);
  if (glCheckFramebufferStatus(FBO::FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    bake_unsupported = true;
    baked_valid = false;
    restore();
    return;
  }

  glViewport(0, 0, GLsizei(allocated.width), GLsizei(allocated.height));
  OpenGL::viewport_size = {allocated.width, allocated.height};
  OpenGL::translate = {0, 0};
  OpenGL::projection_matrix = glm::ortho<float>(
    0.f, float(allocated.width), 0.f, float(allocated.height), -1.f, 1.f);
  OpenGL::UpdateShaderProjectionMatrix();
  OpenGL::UpdateShaderTranslate();

  glActiveTexture(GL_TEXTURE0);
  height_texture->Bind();
  glActiveTexture(GL_TEXTURE1);
  ramp_texture->Bind();
  glActiveTexture(GL_TEXTURE0);

  OpenGL::hillshade_shader->Use();
  glUniform1f(OpenGL::hillshade_bake_uv, 1.f);

  const unsigned q = std::max(1u, quantisation_effective);
  glUniform2f(OpenGL::hillshade_texel_step,
              GLfloat(q) / allocated.width,
              GLfloat(q) / allocated.height);
  glUniform3f(OpenGL::hillshade_sun,
              GLfloat(sun_sx), GLfloat(sun_sy), GLfloat(sun_sz));
  glUniform1f(OpenGL::hillshade_contrast, GLfloat(contrast_for_draw));
  glUniform1f(OpenGL::hillshade_height_slope_factor,
              GLfloat(height_slope_factor_for_draw));
  glUniform1f(OpenGL::hillshade_height_div,
              GLfloat(1u << height_scale_for_draw));
  glUniform1f(OpenGL::hillshade_q, GLfloat(q));
  glUniform1f(OpenGL::hillshade_do_shading, shading_for_draw ? 1.f : 0.f);
  glUniform2f(OpenGL::hillshade_height_texel,
              1.f / GLfloat(allocated.width),
              1.f / GLfloat(allocated.height));
  glUniform2f(OpenGL::hillshade_height_origin,
              GLfloat(height_origin_x) / GLfloat(allocated.width),
              GLfloat(height_origin_y) / GLfloat(allocated.height));
  glUniform2f(OpenGL::hillshade_height_span,
              GLfloat(matrix_size.x) / allocated.width,
              GLfloat(matrix_size.y) / allocated.height);
  glUniform1f(OpenGL::hillshade_contour_div,
              GLfloat(contour_div_for_draw));
  glUniform1f(OpenGL::hillshade_contour_thickness,
              GLfloat(std::min(contour_thickness, 7u)));

  const float inv_w = 1.f / float(allocated.width);
  const float inv_h = 1.f / float(allocated.height);
  const auto bake_rect = [&](unsigned x, unsigned y,
                             unsigned w, unsigned h) noexcept {
    if (w == 0 || h == 0)
      return;

    const FloatPoint2D pos[4] = {
      {float(x), float(y)},
      {float(x + w), float(y)},
      {float(x), float(y + h)},
      {float(x + w), float(y + h)},
    };
    const GLfloat uv[8] = {
      x * inv_w, y * inv_h,
      (x + w) * inv_w, y * inv_h,
      x * inv_w, (y + h) * inv_h,
      (x + w) * inv_w, (y + h) * inv_h,
    };
    const ScopeVertexPointer vp(pos);
    glEnableVertexAttribArray(OpenGL::Attribute::TEXCOORD);
    glVertexAttribPointer(OpenGL::Attribute::TEXCOORD, 2, GL_FLOAT,
                          GL_FALSE, 0, uv);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(OpenGL::Attribute::TEXCOORD);
  };

  const unsigned mw = matrix_size.x;
  const unsigned mh = matrix_size.y;
  unsigned pad = 1;
  if (quantisation_effective > 0)
    pad = std::max(pad, quantisation_effective);
  if (contour_div_for_draw > 0)
    pad = std::max(pad, std::max(1u, contour_thickness));

  const bool full = key_changed || shade_full || n_shade_rects == 0;
#ifdef STOP_WATCH
  LogFmt("Terrain bake {} {}x{} pad={}",
         full ? "full" : "strip", mw, mh, full ? 0 : pad);
#endif
  if (full) {
    bake_rect(0, 0, mw, mh);
  } else {
    for (unsigned i = 0; i < n_shade_rects; ++i) {
      const ShadeRect r = shade_rects[i];
      int x0 = int(r.x) - int(pad);
      int y0 = int(r.y) - int(pad);
      int x1 = int(r.x) + int(r.w) + int(pad);
      int y1 = int(r.y) + int(r.h) + int(pad);
      if (x1 - x0 >= int(mw)) {
        x0 = 0;
        x1 = int(mw);
      }
      if (y1 - y0 >= int(mh)) {
        y0 = 0;
        y1 = int(mh);
      }

      const auto along = [](int a, int b, int n, auto &&emit) {
        if (b <= a)
          return;
        if (a < 0) {
          emit(0, b);
          emit(n + a, n);
        } else if (b > n) {
          emit(a, n);
          emit(0, b - n);
        } else {
          emit(a, b);
        }
      };
      along(x0, x1, int(mw), [&](int xa, int xb) {
        along(y0, y1, int(mh), [&](int ya, int yb) {
          bake_rect(unsigned(xa), unsigned(ya),
                    unsigned(xb - xa), unsigned(yb - ya));
        });
      });
    }
  }

  baked_key = key;
  baked_valid = true;
  shade_full = false;
  n_shade_rects = 0;
  restore();
}

void
RasterRenderer::DrawHillshade(const WindowProjection &projection,
                              float alpha) const noexcept
{
  assert(bounds.IsValid());
  assert(height_texture != nullptr);
  assert(ramp_texture != nullptr);

  BakeShade();

  const BulkPixelPoint vertices[] = {
    projection.GeoToScreen(bounds.GetNorthWest()),
    projection.GeoToScreen(bounds.GetNorthEast()),
    projection.GeoToScreen(bounds.GetSouthWest()),
    projection.GeoToScreen(bounds.GetSouthEast()),
  };

  const PixelSize allocated = height_texture->GetAllocatedSize();
  const auto matrix_size = height_matrix.GetSize();
  const GLfloat x1 = GLfloat(matrix_size.x) / allocated.width;
  const GLfloat y1 = GLfloat(matrix_size.y) / allocated.height;
  const bool blit = baked_valid && shade_texture != nullptr &&
    OpenGL::hillshade_blit_shader != nullptr;

  glActiveTexture(GL_TEXTURE0);
  if (blit)
    shade_texture->Bind();
  else
    height_texture->Bind();

  if (blit) {
    OpenGL::hillshade_blit_shader->Use();
    glUniform2f(OpenGL::hillshade_blit_height_origin,
                GLfloat(height_origin_x) / GLfloat(allocated.width),
                GLfloat(height_origin_y) / GLfloat(allocated.height));
    glUniform2f(OpenGL::hillshade_blit_height_span, x1, y1);
    SetHillshadeBlitProjection(projection, bounds);
  } else {
    glActiveTexture(GL_TEXTURE1);
    ramp_texture->Bind();
    glActiveTexture(GL_TEXTURE0);

    OpenGL::hillshade_shader->Use();

    const unsigned q = std::max(1u, quantisation_effective);
    glUniform2f(OpenGL::hillshade_texel_step,
                GLfloat(q) / allocated.width,
                GLfloat(q) / allocated.height);
    glUniform3f(OpenGL::hillshade_sun,
                GLfloat(sun_sx), GLfloat(sun_sy), GLfloat(sun_sz));
    glUniform1f(OpenGL::hillshade_contrast, GLfloat(contrast_for_draw));
    glUniform1f(OpenGL::hillshade_height_slope_factor,
                GLfloat(height_slope_factor_for_draw));
    glUniform1f(OpenGL::hillshade_height_div,
                GLfloat(1u << height_scale_for_draw));
    glUniform1f(OpenGL::hillshade_q, GLfloat(q));
    glUniform1f(OpenGL::hillshade_do_shading, shading_for_draw ? 1.f : 0.f);
    glUniform2f(OpenGL::hillshade_height_texel,
                1.f / GLfloat(allocated.width),
                1.f / GLfloat(allocated.height));
    glUniform2f(OpenGL::hillshade_height_origin,
                GLfloat(height_origin_x) / GLfloat(allocated.width),
                GLfloat(height_origin_y) / GLfloat(allocated.height));
    glUniform2f(OpenGL::hillshade_height_span, x1, y1);
    glUniform1f(OpenGL::hillshade_contour_div,
                GLfloat(contour_div_for_draw));
    glUniform1f(OpenGL::hillshade_contour_thickness,
                GLfloat(std::min(contour_thickness, 7u)));
    glUniform1f(OpenGL::hillshade_bake_uv, 0.f);

    /* The fragment shader maps each pixel with the same projection
       as airspace.  This quad only has to cover the bounds.  The
       texcoord split is the fallback for a GPU without fragment
       highp, so a scrolled height ring still meets. */
    SetHillshadeProjection(projection, bounds);
  }

  const auto draw_pieces = [&]() {
    if (height_origin_x == 0 && height_origin_y == 0) {
      const GLfloat coord[] = {
        0, 0,
        x1, 0,
        0, y1,
        x1, y1,
      };
      const ScopeVertexPointer vp(vertices);
      glEnableVertexAttribArray(OpenGL::Attribute::TEXCOORD);
      glVertexAttribPointer(OpenGL::Attribute::TEXCOORD, 2, GL_FLOAT,
                            GL_FALSE, 0, coord);
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
      glDisableVertexAttribArray(OpenGL::Attribute::TEXCOORD);
      return;
    }

    struct Span {
      float logical0, logical1, tex0, tex1;
    };
    Span xs[2], ys[2];
    unsigned nx = 1, ny = 1;
    xs[0] = {0.f, 1.f, 0.f, x1};
    ys[0] = {0.f, 1.f, 0.f, y1};
    if (height_origin_x != 0) {
      const float seam =
        float(matrix_size.x - height_origin_x) / float(matrix_size.x);
      const float u = float(height_origin_x) / float(allocated.width);
      xs[0] = {0.f, seam, u, x1};
      xs[1] = {seam, 1.f, 0.f, u};
      nx = 2;
    }
    if (height_origin_y != 0) {
      const float seam =
        float(matrix_size.y - height_origin_y) / float(matrix_size.y);
      const float v = float(height_origin_y) / float(allocated.height);
      ys[0] = {0.f, seam, v, y1};
      ys[1] = {seam, 1.f, 0.f, v};
      ny = 2;
    }

    const auto at = [&](float lx, float ly) {
      const GeoPoint geo(bounds.GetWest() +
                         bounds.GetWidth() * double(lx),
                         bounds.GetNorth() -
                         bounds.GetHeight() * double(ly));
      const auto p = projection.GeoToScreen(geo);
      return FloatPoint2D{float(p.x), float(p.y)};
    };

    ScopeVertexPointer vp;
    glEnableVertexAttribArray(OpenGL::Attribute::TEXCOORD);
    for (unsigned j = 0; j < ny; ++j) {
      for (unsigned i = 0; i < nx; ++i) {
        const Span &sx = xs[i];
        const Span &sy = ys[j];
        const FloatPoint2D pos[4] = {
          at(sx.logical0, sy.logical0),
          at(sx.logical1, sy.logical0),
          at(sx.logical0, sy.logical1),
          at(sx.logical1, sy.logical1),
        };
        const GLfloat uv[8] = {
          sx.tex0, sy.tex0,
          sx.tex1, sy.tex0,
          sx.tex0, sy.tex1,
          sx.tex1, sy.tex1,
        };
        vp.Update(pos);
        glVertexAttribPointer(OpenGL::Attribute::TEXCOORD, 2, GL_FLOAT,
                              GL_FALSE, 0, uv);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
      }
    }
    glDisableVertexAttribArray(OpenGL::Attribute::TEXCOORD);
  };

  if (alpha < 1.0f) {
    const GLBlend blend(alpha);
    draw_pieces();
  } else {
    draw_pieces();
  }

  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, 0);
  glActiveTexture(GL_TEXTURE0);
  OpenGL::solid_shader->Use();
}

#endif

void
RasterRenderer::Draw([[maybe_unused]] Canvas &canvas,
                     const WindowProjection &projection,
                     [[maybe_unused]] bool transparent_white,
                     [[maybe_unused]] float alpha) const noexcept
{
#ifdef ENABLE_OPENGL
  if (!bounds.IsValid() || !bounds.Overlaps(projection.GetScreenBounds()))
    return;

  if (shader_hillshade && height_texture && ramp_texture) {
    DrawHillshade(projection, alpha);
    return;
  }

  if (image == nullptr)
    return;

  const ScopeTextureConstantAlpha blend(has_alpha, alpha);

  DrawGeoBitmap(*image,
                PixelSize{height_matrix.GetSize()},
                bounds,
                projection);
#else
  image->StretchTo(PixelSize{height_matrix.GetSize()},
                   canvas, projection.GetScreenSize(),
                   transparent_white, has_alpha, alpha);
#endif
}
