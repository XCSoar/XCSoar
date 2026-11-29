// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#ifdef ENABLE_OPENGL

#include "AirspaceRenderer.hpp"
#include "AirspaceRendererSettings.hpp"
#include "Projection/WindowProjection.hpp"
#include "Projection/MapLod.hpp"
#include "ui/canvas/Canvas.hpp"
#include "MapWindow/MapCanvas.hpp"
#include "Look/AirspaceLook.hpp"
#include "Airspace/Airspaces.hpp"
#include "Airspace/AirspacePolygon.hpp"
#include "Airspace/AirspaceCircle.hpp"
#include "Airspace/AirspaceWarningCopy.hpp"
#include "Airspace/AbstractAirspace.hpp"
#include "Airspace/AirspaceClass.hpp"
#include "Geo/SearchPointVector.hpp"
#include "Geo/GeoBounds.hpp"
#include "ui/canvas/opengl/Scope.hpp"
#include "ui/canvas/opengl/Geo.hpp"
#include "ui/canvas/opengl/Shaders.hpp"
#include "ui/canvas/opengl/Program.hpp"
#include "Geo/FAISphere.hpp"
#include "util/MapBenchToggles.hpp"
#include "AirspaceLod.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_set>

/**
 * Stencil bits used by the airspace renderers.
 */
static constexpr GLuint FILL_STENCIL = 1;
static constexpr GLuint OUTLINE_STENCIL = 2;
static constexpr GLuint POLYGON_STENCIL = 4;
/** Cleared-airspace interior.  Bit 2 is already POLYGON_STENCIL. */
static constexpr GLuint CLEARANCE_STENCIL = 8;
/** Thick-pen ring along a cleared boundary. */
static constexpr GLuint CLEARED_RING_STENCIL = 16;
/** Pixels already painted, or stamped as cleared interior or ring. */
static constexpr GLuint CLEARED_RING_PADDING_MASK =
  FILL_STENCIL | OUTLINE_STENCIL |
  CLEARANCE_STENCIL | CLEARED_RING_STENCIL;
static constexpr GLint EVEN_ODD_STENCIL_BITS = 3;

static_assert(POLYGON_STENCIL < (1u << EVEN_ODD_STENCIL_BITS));
static_assert((FILL_STENCIL | OUTLINE_STENCIL | POLYGON_STENCIL |
               CLEARANCE_STENCIL | CLEARED_RING_STENCIL) ==
              FILL_STENCIL + OUTLINE_STENCIL + POLYGON_STENCIL +
              CLEARANCE_STENCIL + CLEARED_RING_STENCIL);

/**
 * The maximum number of vertices handled by the allocation-free even-odd
 * renderer.  Larger clipped polygons fall back to the generic renderer.
 */
static constexpr unsigned MAX_AIRSPACE_VERTICES = 64000;
// 6 edge vertices + 6 miter-join vertices = 12 vertices per input point.
static constexpr unsigned MAX_PADDING_VERTICES = MAX_AIRSPACE_VERTICES * 12;

static_assert(MAX_AIRSPACE_VERTICES + 2 <=
              unsigned(std::numeric_limits<GLsizei>::max()));
static_assert(MAX_PADDING_VERTICES <=
              unsigned(std::numeric_limits<GLsizei>::max()));

/**
 * The OpenGL airspace renderer draws serially in one context.  Reusing this
 * fixed workspace avoids per-frame allocation for the even-odd and padding
 * geometry added by this renderer.
 */
struct AirspaceWorkspace {
  std::array<FloatPoint2D, MAX_AIRSPACE_VERTICES + 2> fan;
  std::array<FloatPoint2D, MAX_AIRSPACE_VERTICES> points;
  std::array<FloatPoint2D, MAX_AIRSPACE_VERTICES> normals;
  std::array<FloatPoint2D, MAX_PADDING_VERTICES> triangles;
};

static AirspaceWorkspace airspace_workspace;

static constexpr float PADDING_MITER_LIMIT = 4;

/**
 * Build a wide closed line with miter joins and bounded bevel joins as
 * independent triangles.
 *
 * The generic OpenGL line strip builder changes the strip orientation at
 * acute bends.  The explicit geometry keeps the join choice stable while
 * panning.  Normal corners use the familiar mitered appearance; only an
 * extreme miter or a reversal is bevelled.
 */
static unsigned
BuildPaddingFromWorkspace(unsigned size, float line_width) noexcept
{
  if (size < 3 || size > MAX_AIRSPACE_VERTICES)
    return 0;

  auto &points = airspace_workspace.points;
  auto &normals = airspace_workspace.normals;

  const float half_width = line_width * 0.5f;
  for (unsigned i = 0; i < size; ++i) {
    const auto &a = points[i];
    const auto &b = points[(i + 1) % size];
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float length = std::hypot(dx, dy);
    if (length <= 0)
      return 0;

    const float scale = half_width / length;
    normals[i] = {-dy * scale, dx * scale};
  }

  unsigned n = 0;
  const auto append = [&n](FloatPoint2D p) noexcept {
    airspace_workspace.triangles[n++] = p;
  };

  for (unsigned i = 0; i < size; ++i) {
    const auto &a = points[i];
    const auto &b = points[(i + 1) % size];
    const auto &normal = normals[i];
    const auto a_left = a + normal;
    const auto a_right = a - normal;
    const auto b_left = b + normal;
    const auto b_right = b - normal;

    append(a_left);
    append(a_right);
    append(b_left);
    append(b_left);
    append(a_right);
    append(b_right);

    const auto &previous = points[(i + size - 1) % size];
    const auto previous_direction = a - previous;
    const auto next_direction = b - a;
    const auto &previous_normal = normals[(i + size - 1) % size];
    const auto bend = CrossProduct(previous_normal, normal);
    if (bend == 0)
      continue;

    const float outside = bend > 0 ? -1.f : 1.f;
    const auto previous_offset = a + previous_normal * outside;
    const auto next_offset = a + normal * outside;
    const auto denominator = CrossProduct(previous_direction, next_direction);

    if (std::fabs(denominator) > 1e-6f) {
      const float t = CrossProduct(next_offset - previous_offset,
                                   next_direction) / denominator;
      const auto miter = previous_offset + previous_direction * t;
      const float miter_length = std::hypot(miter.x - a.x, miter.y - a.y);
      if (miter_length <= PADDING_MITER_LIMIT * half_width) {
        if (bend > 0) {
          append(a);
          append(previous_offset);
          append(miter);
          append(a);
          append(miter);
          append(next_offset);
        } else {
          append(a);
          append(miter);
          append(previous_offset);
          append(a);
          append(next_offset);
          append(miter);
        }
        continue;
      }
    }

    append(a);
    if (bend > 0) {
      append(previous_offset);
      append(next_offset);
    } else {
      append(next_offset);
      append(previous_offset);
    }
  }

  return n;
}

static unsigned
BuildPaddingLoop(const BulkPixelPoint *src, unsigned src_size,
                 float line_width) noexcept
{
  if (src_size < 3 || src_size > MAX_AIRSPACE_VERTICES)
    return 0;

  auto &points = airspace_workspace.points;

  unsigned size = 0;
  for (unsigned i = 0; i < src_size; ++i) {
    if (size == 0 ||
        points[size - 1].x != src[i].x || points[size - 1].y != src[i].y)
      points[size++] = {float(src[i].x), float(src[i].y)};
  }

  if (size > 1 && points[0] == points[size - 1])
    --size;

  return BuildPaddingFromWorkspace(size, line_width);
}

/**
 * Fill a possibly degenerate polygon using the even-odd rule.
 *
 * Clipping and projection to integer screen coordinates may turn an otherwise
 * valid airspace polygon into a self-touching polygon.  Ear clipping cannot
 * triangulate such a polygon, but toggling a stencil bit for every triangle in
 * a fan leaves that bit set exactly where an odd number of triangles overlap.
 * This also handles self-intersections consistently.
 *
 * The caller must have selected the fill brush, enabled stencil testing and
 * initialized polygon_stencil to zero.  The temporary bit is cleared again
 * before returning.
 */
struct EvenOddCoverage {
  const FloatPoint2D *vertices;
  unsigned num_vertices;
  BulkPixelPoint bounds[4];
};

/** Fan and cover rectangle shared by the fill and the clearance stamp. */
static EvenOddCoverage
PrepareEvenOddCoverage(const BulkPixelPoint *points,
                       unsigned num_points) noexcept
{
  if (points == nullptr || num_points == 0)
    return {nullptr, 0, {}};

  auto min_x = points[0].x;
  auto max_x = points[0].x;
  auto min_y = points[0].y;
  auto max_y = points[0].y;
  for (unsigned i = 1; i < num_points; ++i) {
    min_x = std::min(min_x, points[i].x);
    max_x = std::max(max_x, points[i].x);
    min_y = std::min(min_y, points[i].y);
    max_y = std::max(max_y, points[i].y);
  }

  /* Don't use a boundary vertex as the fan origin.  An acute first vertex
     would make every triangle converge at the least numerically stable part
     of the polygon.  A sub-pixel origin near the bounds center keeps narrow
     corners local to their two adjacent triangles. */
  auto &fan = airspace_workspace.fan;
  fan[0] = {
    (float(min_x) + float(max_x)) * 0.5f + 0.25f,
    (float(min_y) + float(max_y)) * 0.5f + 0.375f,
  };
  for (unsigned i = 0; i < num_points; ++i)
    fan[i + 1] = {float(points[i].x), float(points[i].y)};
  fan[num_points + 1] = fan[1];

  // Extend the cover by one pixel so its edge rules also clear every stencil
  // fragment written along the polygon's maximum coordinates.
  return {
    fan.data(),
    num_points + 2,
    {
      {int(min_x) - 1, int(min_y) - 1},
      {int(max_x) + 1, int(min_y) - 1},
      {int(max_x) + 1, int(max_y) + 1},
      {int(min_x) - 1, int(max_y) + 1},
    },
  };
}

static void
DrawEvenOddPolygon(Canvas &canvas, const BulkPixelPoint *points,
                   unsigned num_points, GLuint polygon_stencil,
                   GLuint stencil_value,
                   GLuint stencil_mask) noexcept
{
  const auto coverage = PrepareEvenOddCoverage(points, num_points);
  if (coverage.num_vertices == 0)
    return;

  glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  glStencilFunc(GL_ALWAYS, polygon_stencil, polygon_stencil);
  glStencilMask(polygon_stencil);
  glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT);
  canvas.DrawFilledTriangleFan(coverage.vertices, coverage.num_vertices);

  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glStencilFunc(GL_EQUAL, stencil_value | polygon_stencil,
                stencil_mask | polygon_stencil);
  glStencilMask(polygon_stencil);
  glStencilOp(GL_ZERO, GL_ZERO, GL_ZERO);
  canvas.DrawTriangleFan(coverage.bounds, 4);
}

/**
 * Set CLEARANCE_STENCIL where the polygon has odd coverage.
 * POLYGON_STENCIL is scratch and is left clear.  Colour writes stay off.
 * REPLACE keeps a union when several cleared airspaces overlap.
 */
static void
StampEvenOddClearance(Canvas &canvas, const BulkPixelPoint *points,
                      unsigned num_points) noexcept
{
  const auto coverage = PrepareEvenOddCoverage(points, num_points);
  if (coverage.num_vertices == 0)
    return;

  glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  glStencilFunc(GL_ALWAYS, POLYGON_STENCIL, POLYGON_STENCIL);
  glStencilMask(POLYGON_STENCIL);
  glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT);
  canvas.DrawFilledTriangleFan(coverage.vertices, coverage.num_vertices);

  glStencilFunc(GL_EQUAL, POLYGON_STENCIL | CLEARANCE_STENCIL,
                POLYGON_STENCIL);
  glStencilMask(CLEARANCE_STENCIL);
  glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
  canvas.DrawTriangleFan(coverage.bounds, 4);

  glStencilFunc(GL_ALWAYS, 0, 0);
  glStencilMask(POLYGON_STENCIL);
  glStencilOp(GL_KEEP, GL_KEEP, GL_ZERO);
  canvas.DrawTriangleFan(coverage.bounds, 4);
}

class GLModelviewIdentity {
public:
  ~GLModelviewIdentity() noexcept {
    OpenGL::solid_shader->Use();
    glUniformMatrix4fv(OpenGL::solid_modelview, 1, GL_FALSE,
                       glm::value_ptr(glm::mat4(1)));
  }
};

static void
SetGeoModelview(const WindowProjection &projection,
                const GeoPoint &origin) noexcept
{
  OpenGL::solid_shader->Use();
  glUniformMatrix4fv(OpenGL::solid_modelview, 1, GL_FALSE,
                     glm::value_ptr(ToGLM(projection, origin)));
}

static void
DrawEvenOddNative(Canvas &canvas, const FloatPoint2D *points,
                  unsigned num_points, float pad,
                  GLuint polygon_stencil, GLuint stencil_value,
                  GLuint stencil_mask) noexcept
{
  if (points == nullptr || num_points == 0)
    return;

  auto min_x = points[0].x, max_x = points[0].x;
  auto min_y = points[0].y, max_y = points[0].y;
  for (unsigned i = 1; i < num_points; ++i) {
    min_x = std::min(min_x, points[i].x);
    max_x = std::max(max_x, points[i].x);
    min_y = std::min(min_y, points[i].y);
    max_y = std::max(max_y, points[i].y);
  }

  auto &fan = airspace_workspace.fan;
  fan[0] = {
    (min_x + max_x) * 0.5f + pad * 0.25f,
    (min_y + max_y) * 0.5f + pad * 0.375f,
  };
  for (unsigned i = 0; i < num_points; ++i)
    fan[i + 1] = points[i];
  fan[num_points + 1] = fan[1];

  glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  glStencilFunc(GL_ALWAYS, polygon_stencil, polygon_stencil);
  glStencilMask(polygon_stencil);
  glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT);
  canvas.DrawFilledTriangleFan(fan.data(), num_points + 2);

  const FloatPoint2D cover[] = {
    {min_x - pad, min_y - pad},
    {max_x + pad, min_y - pad},
    {max_x + pad, max_y + pad},
    {min_x - pad, max_y + pad},
  };

  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glStencilFunc(GL_EQUAL, stencil_value | polygon_stencil,
                stencil_mask | polygon_stencil);
  glStencilMask(polygon_stencil);
  glStencilOp(GL_ZERO, GL_ZERO, GL_ZERO);
  canvas.DrawFilledTriangleFan(cover, 4);
}

static bool
FillGeoRing(const SearchPointVector &src,
            AirspaceRenderer::GeoPolyCache &cache) noexcept
{
  if (cache.n > 0)
    return cache.n >= 3 && cache.n <= MAX_AIRSPACE_VERTICES;

  unsigned n = src.size();
  if (n < 3)
    return false;
  if (n >= 2 && src[0].GetLocation() == src[n - 1].GetLocation())
    n--;
  if (n < 3 || n > MAX_AIRSPACE_VERTICES)
    return false;
  if (std::size_t(n) * sizeof(FloatPoint2D) >
      AirspaceRenderer::MAX_AIRSPACE_CACHE_BYTES)
    return false;

  cache.origin = src[0].GetLocation();
  cache.ring.GrowDiscard(n);
  for (unsigned i = 0; i < n; ++i) {
    const GeoPoint p = src[i].GetLocation();
    cache.ring[i] = FloatPoint2D(
      float((p.longitude - cache.origin.longitude).AsDelta().Native()),
      float((p.latitude - cache.origin.latitude).Native()));
  }
  cache.n = n;
  return true;
}

static void
EnsureGeoPadding(AirspaceRenderer::GeoPolyCache &cache,
                 const WindowProjection &projection,
                 float pen_width) noexcept
{
  const double scale = projection.GetScale();
  const double cos_lat =
    projection.GetGeoLocation().latitude.fastcosine();
  if (cache.padding_n > 0 && cache.pad_scale == scale &&
      cache.pad_cos == cos_lat)
    return;

  const double scale_r = scale * FAISphere::REARTH;
  const float sx = float(scale_r * cos_lat);
  const float sy = float(-scale_r);
  if (sx == 0 || sy == 0) {
    cache.padding_n = 0;
    return;
  }

  for (unsigned i = 0; i < cache.n; ++i)
    airspace_workspace.points[i] = {
      cache.ring[i].x * sx, cache.ring[i].y * sy
    };

  const unsigned n =
    BuildPaddingFromWorkspace(cache.n, pen_width);
  cache.padding.GrowDiscard(n);
  const float inv_sx = 1.f / sx;
  const float inv_sy = 1.f / sy;
  for (unsigned i = 0; i < n; ++i)
    cache.padding[i] = {
      airspace_workspace.triangles[i].x * inv_sx,
      airspace_workspace.triangles[i].y * inv_sy
    };
  cache.padding_n = n;
  cache.pad_scale = scale;
  cache.pad_cos = cos_lat;
}

/** Restore the OpenGL state changed by a fill-enabled airspace pass. */
class GLStateGuard {
  GLboolean color_write_mask[4];
  GLint stencil_write_mask;
  GLint stencil_func, stencil_ref, stencil_value_mask;
  GLint stencil_fail, stencil_pass_depth_fail, stencil_pass_depth_pass;
  GLint blend_source_rgb, blend_destination_rgb;
  GLint blend_source_alpha, blend_destination_alpha;
  const GLboolean stencil_test_enabled;
  const GLboolean blend_enabled;

public:
  GLStateGuard() noexcept
    :stencil_test_enabled(glIsEnabled(GL_STENCIL_TEST)),
     blend_enabled(glIsEnabled(GL_BLEND))
  {
    glGetBooleanv(GL_COLOR_WRITEMASK, color_write_mask);
    glGetIntegerv(GL_STENCIL_WRITEMASK, &stencil_write_mask);
    glGetIntegerv(GL_STENCIL_FUNC, &stencil_func);
    glGetIntegerv(GL_STENCIL_REF, &stencil_ref);
    glGetIntegerv(GL_STENCIL_VALUE_MASK, &stencil_value_mask);
    glGetIntegerv(GL_STENCIL_FAIL, &stencil_fail);
    glGetIntegerv(GL_STENCIL_PASS_DEPTH_FAIL, &stencil_pass_depth_fail);
    glGetIntegerv(GL_STENCIL_PASS_DEPTH_PASS, &stencil_pass_depth_pass);
    glGetIntegerv(GL_BLEND_SRC_RGB, &blend_source_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &blend_destination_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &blend_source_alpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &blend_destination_alpha);
  }

  ~GLStateGuard() noexcept {
    glColorMask(color_write_mask[0], color_write_mask[1],
                color_write_mask[2], color_write_mask[3]);
    glStencilMask(static_cast<GLuint>(stencil_write_mask));
    glStencilFunc(static_cast<GLenum>(stencil_func), stencil_ref,
                  static_cast<GLuint>(stencil_value_mask));
    glStencilOp(static_cast<GLenum>(stencil_fail),
                static_cast<GLenum>(stencil_pass_depth_fail),
                static_cast<GLenum>(stencil_pass_depth_pass));
    glBlendFuncSeparate(static_cast<GLenum>(blend_source_rgb),
                        static_cast<GLenum>(blend_destination_rgb),
                        static_cast<GLenum>(blend_source_alpha),
                        static_cast<GLenum>(blend_destination_alpha));

    if (stencil_test_enabled)
      glEnable(GL_STENCIL_TEST);
    else
      glDisable(GL_STENCIL_TEST);

    if (blend_enabled)
      glEnable(GL_BLEND);
    else
      glDisable(GL_BLEND);
  }

  GLStateGuard(const GLStateGuard &) = delete;
  GLStateGuard &operator=(const GLStateGuard &) = delete;
};

class AirspaceVisitorRenderer final
  : protected MapCanvas
{
  AirspaceRenderer &owner;
  const AirspaceLook &look;
  const AirspaceWarningCopy &warning_manager;
  const AirspaceRendererSettings &settings;
  const bool use_even_odd;
  const bool use_geo;
  const bool use_outline_stencil;
  /** CLEARED_RING_STENCIL is bit 4, so it needs five stencil bits. */
  const bool use_cleared_ring;
  bool area_fill = true;
  unsigned num_padding_vertices = 0;

public:
  AirspaceVisitorRenderer(Canvas &_canvas, const WindowProjection &_projection,
                          AirspaceRenderer &_owner,
                          const AirspaceLook &_look,
                          const AirspaceWarningCopy &_warnings,
                          const AirspaceRendererSettings &_settings,
                          bool _use_even_odd, bool _use_geo,
                          bool _use_outline_stencil,
                          bool _use_cleared_ring)
    :MapCanvas(_canvas, _projection,
               _projection.GetScreenBounds().Scale(1.1)),
     owner(_owner),
     look(_look), warning_manager(_warnings), settings(_settings),
     use_even_odd(_use_even_odd), use_geo(_use_geo),
     use_outline_stencil(_use_outline_stencil),
     use_cleared_ring(_use_cleared_ring)
  {
    if (use_outline_stencil || use_even_odd) {
      glStencilMask(0xff);
      glClear(GL_STENCIL_BUFFER_BIT);
    }

    if (settings.fill_mode != AirspaceRendererSettings::FillMode::NONE)
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  }

  void SetAreaFill(bool fill) noexcept {
    area_fill = fill;
  }

private:
  /**
   * Continue a neighbour's inside padding across a cleared boundary.
   * Informative airspaces and the cleared airspace itself do not.
   */
  [[nodiscard]]
  bool WantsClearedBoundaryPadding(const AbstractAirspace &airspace,
                                   bool fill_airspace) const noexcept {
    return use_cleared_ring && !fill_airspace &&
           warning_manager.IsWarningCapable(airspace) &&
           !warning_manager.IsClearedAtCurrentAltitude(airspace);
  }

  /** Draw only pixels stamped as the cleared-boundary ring. */
  void SelectClearedRingPadding() noexcept {
    glStencilFunc(GL_EQUAL, CLEARED_RING_STENCIL,
                  CLEARED_RING_PADDING_MASK);
  }

  void VisitCircle(const AirspaceCircle &airspace) {
    const auto type_or_class = airspace.GetTypeOrClass();
    AirspaceClass as_type_or_class = settings.classes[type_or_class].display
      ? type_or_class : airspace.GetClass();
    const AirspaceClassRendererSettings &class_settings =
      settings.classes[as_type_or_class];
    const AirspaceClassLook &class_look = look.classes[as_type_or_class];

    auto screen_center =
      projection.GeoToScreen(airspace.GetReferenceLocation());
    unsigned screen_radius =
      projection.GeoToScreenDistance(airspace.GetRadius());

    if (!warning_manager.IsAcked(airspace) &&
        area_fill &&
        class_settings.fill_mode !=
        AirspaceClassRendererSettings::FillMode::NONE) {
      const GLEnable<GL_STENCIL_TEST> stencil;
      const GLEnable<GL_BLEND> blend;
      SetupInterior(airspace);
      if (warning_manager.HasWarning(airspace) ||
          warning_manager.IsInside(airspace) ||
          look.thick_pen.GetWidth() >= 2 * screen_radius ||
          class_settings.fill_mode ==
          AirspaceClassRendererSettings::FillMode::ALL) {
        // fill whole circle
        canvas.DrawCircle(screen_center, screen_radius);
      } else {
        // draw a ring inside the circle
        Color color = class_look.fill_color;
        Pen pen_donut(look.thick_pen.GetWidth() / 2, color.WithAlpha(90));
        canvas.SelectHollowBrush();
        canvas.Select(pen_donut);
        canvas.DrawCircle(screen_center,
                          screen_radius - look.thick_pen.GetWidth() / 4);

        if (WantsClearedBoundaryPadding(airspace, false)) {
          canvas.Select(Brush(color.WithAlpha(90)));
          canvas.SelectNullPen();
          SelectClearedRingPadding();
          canvas.DrawCircle(screen_center, screen_radius);
        }
      }
    }

    // draw outline
    DrawOutline(airspace, screen_center, screen_radius);
  }

  bool PaintGeoPolygon(const AirspacePolygon &airspace,
                       AirspaceClass as_type_or_class) noexcept {
    if (!use_even_odd || !use_geo)
      return false;
    if (!clip.Overlaps(airspace.GetGeoBounds()))
      return true;

    AirspaceRenderer::GeoPolyCache *cache_ptr = nullptr;
    if (!owner.EnsureGeoPoly(airspace, cache_ptr))
      return false;
    auto &cache = *cache_ptr;

    const AirspaceClassRendererSettings &class_settings =
      settings.classes[as_type_or_class];
    const bool fill_airspace = warning_manager.HasWarning(airspace) ||
      warning_manager.IsInside(airspace) ||
      class_settings.fill_mode ==
      AirspaceClassRendererSettings::FillMode::ALL;
    const auto &wproj =
      static_cast<const WindowProjection &>(projection);
    const float pad = float(1. /
      std::max(wproj.GetScale() * FAISphere::REARTH, 1e-9));

    if (!warning_manager.IsAcked(airspace) &&
        area_fill &&
        class_settings.fill_mode !=
        AirspaceClassRendererSettings::FillMode::NONE) {
      const GLEnable<GL_STENCIL_TEST> stencil;
      const GLModelviewIdentity restore_mv;
      SetGeoModelview(wproj, cache.origin);

      if (!fill_airspace) {
        const std::size_t before =
          std::size_t(cache.ring.capacity()) * sizeof(FloatPoint2D) +
          std::size_t(cache.padding.capacity()) * sizeof(FloatPoint2D);
        EnsureGeoPadding(cache, wproj,
                         float(look.thick_pen.GetWidth()));
        const std::size_t after =
          std::size_t(cache.ring.capacity()) * sizeof(FloatPoint2D) +
          std::size_t(cache.padding.capacity()) * sizeof(FloatPoint2D);
        owner.AdjustCacheBytes(before, after);
        if (cache.padding_n == 0)
          return false;
        SetFillStencil();
        canvas.DrawFilledTriangles(cache.padding.data(),
                                   cache.padding_n);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      }

      {
        SetupInterior(airspace, !fill_airspace);
        const GLEnable<GL_BLEND> blend;
        DrawEvenOddNative(canvas, cache.ring.data(), cache.n, pad,
                          fill_airspace ? FILL_STENCIL : POLYGON_STENCIL,
                          fill_airspace ? 0 : FILL_STENCIL,
                          FILL_STENCIL | OUTLINE_STENCIL |
                          CLEARANCE_STENCIL);
        if (WantsClearedBoundaryPadding(airspace, fill_airspace)) {
          DrawEvenOddNative(canvas, cache.ring.data(), cache.n, pad,
                            POLYGON_STENCIL, CLEARED_RING_STENCIL,
                            CLEARED_RING_PADDING_MASK);
        }
      }

      if (!fill_airspace) {
        ClearFillStencil();
        canvas.DrawFilledTriangles(cache.padding.data(),
                                   cache.padding_n);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      }
    }

    DrawOutline(airspace);
    return true;
  }

  void VisitPolygon(const AirspacePolygon &airspace) {
    const auto type_or_class = airspace.GetTypeOrClass();
    AirspaceClass as_type_or_class = settings.classes[type_or_class].display
      ? type_or_class : airspace.GetClass();
    if (PaintGeoPolygon(airspace, as_type_or_class))
      return;

    if (!owner.PrepareCachedPolygon(*this, airspace, use_even_odd))
      return;

    /* Cached geographic triangles: pan only reprojects.  Even-odd
       clip is the fallback when ear-clip fails or the ring is huge. */
    if (!use_even_odd || num_triangle_indices >= 3 ||
        num_raster_points > MAX_AIRSPACE_VERTICES) {
      VisitPreparedPolygon(airspace, as_type_or_class);
      return;
    }

    const AirspaceClassRendererSettings &class_settings =
      settings.classes[as_type_or_class];

    bool fill_airspace = warning_manager.HasWarning(airspace) ||
      warning_manager.IsInside(airspace) ||
      class_settings.fill_mode ==
      AirspaceClassRendererSettings::FillMode::ALL;

    if (!warning_manager.IsAcked(airspace) &&
        area_fill &&
        class_settings.fill_mode !=
        AirspaceClassRendererSettings::FillMode::NONE) {
      const GLEnable<GL_STENCIL_TEST> stencil;

      if (!fill_airspace) {
        // set stencil for filling (bit 0)
        num_padding_vertices = BuildPaddingLoop(raster_points.data(),
                                                num_raster_points,
                                                look.thick_pen.GetWidth());
        if (num_padding_vertices == 0) {
          VisitPreparedPolygon(airspace, as_type_or_class);
          return;
        }
        SetFillStencil();
        DrawPreparedPadding();
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      }

      // fill interior without overpainting any previous outlines
      {
        SetupInterior(airspace, !fill_airspace);
        const GLEnable<GL_BLEND> blend;
        DrawEvenOddPolygon(canvas, raster_points.data(), num_raster_points,
                           fill_airspace ? FILL_STENCIL : POLYGON_STENCIL,
                           fill_airspace ? 0 : FILL_STENCIL,
                           FILL_STENCIL | OUTLINE_STENCIL |
                           CLEARANCE_STENCIL);

        if (WantsClearedBoundaryPadding(airspace, fill_airspace)) {
          DrawEvenOddPolygon(canvas, raster_points.data(),
                             num_raster_points, POLYGON_STENCIL,
                             CLEARED_RING_STENCIL,
                             CLEARED_RING_PADDING_MASK);
        }
      }

      if (!fill_airspace) {
        // clear fill stencil (bit 0)
        ClearFillStencil();
        DrawPreparedPadding();
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      }
    }

    // draw outline
    DrawOutline(airspace);
  }

public:
  void Visit(const AbstractAirspace &airspace) {
    switch (airspace.GetShape()) {
    case AbstractAirspace::Shape::CIRCLE:
      VisitCircle((const AirspaceCircle &)airspace);
      break;

    case AbstractAirspace::Shape::POLYGON:
      VisitPolygon((const AirspacePolygon &)airspace);
      break;
    }
  }

  /**
   * Pre-pass: stamp each cleared airspace's interior into
   * CLEARANCE_STENCIL and its thick-pen ring into
   * CLEARED_RING_STENCIL.  The interior suppresses warning fill.
   * The ring extends a neighbour's padding across the boundary.
   */
  void VisitClearance(const AbstractAirspace &airspace) {
    if (!warning_manager.IsClearedAtCurrentAltitude(airspace))
      return;

    const GLEnable<GL_STENCIL_TEST> stencil;

    switch (airspace.GetShape()) {
    case AbstractAirspace::Shape::CIRCLE: {
      const auto &circle = (const AirspaceCircle &)airspace;
      auto screen_center =
        projection.GeoToScreen(circle.GetReferenceLocation());
      unsigned screen_radius =
        projection.GeoToScreenDistance(circle.GetRadius());

      SetClearanceStencil();
      canvas.DrawCircle(screen_center, screen_radius);

      if (use_cleared_ring) {
        SetClearedRingStencil();
        canvas.DrawCircle(screen_center, screen_radius);
      }
      break;
    }

    case AbstractAirspace::Shape::POLYGON: {
      const auto &polygon = (const AirspacePolygon &)airspace;
      /* Even-odd clearance needs the view-box clip ring, not the
         triangulated path that leaves raster_points empty. */
      if (!PreparePolygon(polygon.GetPoints(), true))
        break;

      if (use_even_odd && num_raster_points <= MAX_AIRSPACE_VERTICES)
        StampEvenOddClearance(canvas, raster_points.data(),
                              num_raster_points);
      else {
        SetClearanceStencil();
        DrawPrepared();
      }

      if (use_cleared_ring) {
        SetClearedRingStencil();
        DrawPrepared();
      }
      break;
    }
    }

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  }

private:
  void VisitPreparedPolygon(const AirspacePolygon &airspace,
                            AirspaceClass as_type_or_class) {
    const AirspaceClassRendererSettings &class_settings =
      settings.classes[as_type_or_class];
    const bool fill_airspace = warning_manager.HasWarning(airspace) ||
      warning_manager.IsInside(airspace) ||
      class_settings.fill_mode == AirspaceClassRendererSettings::FillMode::ALL;

    if (!warning_manager.IsAcked(airspace) &&
        area_fill &&
        class_settings.fill_mode !=
        AirspaceClassRendererSettings::FillMode::NONE) {
      const GLEnable<GL_STENCIL_TEST> stencil;

      if (!fill_airspace) {
        SetFillStencil();
        DrawPrepared();
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      }

      {
        SetupInterior(airspace, !fill_airspace);
        const GLEnable<GL_BLEND> blend;
        DrawPrepared();

        if (WantsClearedBoundaryPadding(airspace, fill_airspace)) {
          SelectClearedRingPadding();
          DrawPrepared();
        }
      }

      if (!fill_airspace) {
        ClearFillStencil();
        DrawPrepared();
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      }
    }

    DrawOutline(airspace);
  }

  void DrawOutline(const AbstractAirspace &airspace) noexcept {
    if (!SetupOutline(airspace))
      return;

    /* ClipPolygon inserts view-box edges; stroke the original ring. */
    if (use_outline_stencil) {
      const GLEnable<GL_STENCIL_TEST> stencil;
      DrawPolygonOutline(airspace.GetPoints());
    } else
      DrawPolygonOutline(airspace.GetPoints());
  }

  void DrawOutline(const AbstractAirspace &airspace, PixelPoint center,
                   unsigned radius) noexcept {
    if (!SetupOutline(airspace))
      return;

    if (use_outline_stencil) {
      const GLEnable<GL_STENCIL_TEST> stencil;
      canvas.DrawCircle(center, radius);
    } else
      canvas.DrawCircle(center, radius);
  }

  bool SetupOutline(const AbstractAirspace &airspace) {
    const auto type_or_class = airspace.GetTypeOrClass();
    AirspaceClass as_type_or_class = settings.classes[type_or_class].display
      ? type_or_class : airspace.GetClass();

    if (settings.black_outline)
      canvas.SelectBlackPen();
    else if (settings.classes[as_type_or_class].border_width == 0)
      // Don't draw outlines if border_width == 0
      return false;
    else
      canvas.Select(look.classes[as_type_or_class].border_pen);

    canvas.SelectHollowBrush();

    if (use_outline_stencil) {
      // Set bit 1 in the stencil buffer where the outline is drawn.
      glStencilFunc(GL_ALWAYS, FILL_STENCIL | OUTLINE_STENCIL,
                    FILL_STENCIL | OUTLINE_STENCIL);
      glStencilMask(OUTLINE_STENCIL);
      glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    }

    return true;
  }

  void SetupInterior(const AbstractAirspace &airspace,
                     bool check_fillstencil = false) {
    const auto type_or_class = airspace.GetTypeOrClass();
    AirspaceClass as_type_or_class = settings.classes[type_or_class].display
      ? type_or_class : airspace.GetClass();
    const AirspaceClassLook &class_look = look.classes[as_type_or_class];

    /* Restrict drawing area: don't paint over previously drawn
       outlines and don't paint inside cleared airspaces
       (CLEARANCE_STENCIL, set by VisitClearance). */
    if (check_fillstencil)
      glStencilFunc(GL_EQUAL, FILL_STENCIL,
                    FILL_STENCIL | OUTLINE_STENCIL | CLEARANCE_STENCIL);
    else
      glStencilFunc(GL_EQUAL, 0, OUTLINE_STENCIL | CLEARANCE_STENCIL);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);

    canvas.Select(Brush(class_look.fill_color.WithAlpha(90)));
    canvas.SelectNullPen();
  }

  void SetClearanceStencil() {
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilFunc(GL_ALWAYS, CLEARANCE_STENCIL, CLEARANCE_STENCIL);
    glStencilMask(CLEARANCE_STENCIL);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

    canvas.SelectNullPen();
    canvas.SelectBlackBrush();
  }

  /** Write the thick-pen ring along a cleared boundary. */
  void SetClearedRingStencil() {
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilFunc(GL_ALWAYS, CLEARED_RING_STENCIL, CLEARED_RING_STENCIL);
    glStencilMask(CLEARED_RING_STENCIL);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

    canvas.SelectHollowBrush();
    canvas.Select(look.thick_pen);
  }

  void SetFillStencil() {
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilFunc(GL_ALWAYS, FILL_STENCIL | OUTLINE_STENCIL,
                  FILL_STENCIL | OUTLINE_STENCIL);
    glStencilMask(FILL_STENCIL);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

    canvas.SelectBlackBrush();
    canvas.SelectNullPen();
  }

  void ClearFillStencil() {
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilFunc(GL_ALWAYS, FILL_STENCIL | OUTLINE_STENCIL,
                  FILL_STENCIL | OUTLINE_STENCIL);
    glStencilMask(FILL_STENCIL);
    glStencilOp(GL_KEEP, GL_KEEP, GL_ZERO);

    canvas.SelectBlackBrush();
    canvas.SelectNullPen();
  }

  void DrawPreparedPadding() noexcept {
    canvas.DrawFilledTriangles(airspace_workspace.triangles.data(),
                               num_padding_vertices);
  }
};

class AirspaceFillRenderer final
  : protected MapCanvas
{
  AirspaceRenderer &owner;
  const AirspaceLook &look;
  const AirspaceWarningCopy &warning_manager;
  const AirspaceRendererSettings &settings;
  const bool use_even_odd;
  const bool use_geo;
  const bool use_outline_stencil;
  bool area_fill = true;

public:
  AirspaceFillRenderer(Canvas &_canvas, const WindowProjection &_projection,
                       AirspaceRenderer &_owner,
                       const AirspaceLook &_look,
                       const AirspaceWarningCopy &_warnings,
                       const AirspaceRendererSettings &_settings,
                       bool _use_even_odd, bool _use_geo,
                       bool _use_outline_stencil)
    :MapCanvas(_canvas, _projection,
               _projection.GetScreenBounds().Scale(1.1)),
     owner(_owner),
     look(_look), warning_manager(_warnings), settings(_settings),
     use_even_odd(_use_even_odd), use_geo(_use_geo),
     use_outline_stencil(_use_outline_stencil)
  {
    if (use_outline_stencil || use_even_odd) {
      glStencilMask(0xff);
      glClear(GL_STENCIL_BUFFER_BIT);
    }

    if (settings.fill_mode != AirspaceRendererSettings::FillMode::NONE)
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  }

  void SetAreaFill(bool fill) noexcept {
    area_fill = fill;
  }

private:
  void VisitCircle(const AirspaceCircle &airspace) {
    auto screen_center =
      projection.GeoToScreen(airspace.GetReferenceLocation());
    unsigned screen_radius =
      projection.GeoToScreenDistance(airspace.GetRadius());

    if (!warning_manager.IsAcked(airspace) &&
        area_fill && SetupInterior(airspace)) {
      if (use_outline_stencil) {
        const GLEnable<GL_STENCIL_TEST> stencil;
        const GLEnable<GL_BLEND> blend;
        canvas.DrawCircle(screen_center, screen_radius);
      } else {
        const GLEnable<GL_BLEND> blend;
        canvas.DrawCircle(screen_center, screen_radius);
      }
    }

    DrawOutline(airspace, screen_center, screen_radius);
  }

  bool PaintGeoPolygon(const AirspacePolygon &airspace) noexcept {
    if (!use_even_odd || !use_geo)
      return false;
    if (!clip.Overlaps(airspace.GetGeoBounds()))
      return true;

    AirspaceRenderer::GeoPolyCache *cache_ptr = nullptr;
    if (!owner.EnsureGeoPoly(airspace, cache_ptr))
      return false;
    auto &cache = *cache_ptr;

    const auto &wproj =
      static_cast<const WindowProjection &>(projection);
    const float pad = float(1. /
      std::max(wproj.GetScale() * FAISphere::REARTH, 1e-9));

    if (!warning_manager.IsAcked(airspace) &&
        area_fill && SetupInterior(airspace)) {
      const GLEnable<GL_STENCIL_TEST> stencil;
      const GLEnable<GL_BLEND> blend;
      const GLModelviewIdentity restore_mv;
      SetGeoModelview(wproj, cache.origin);
      DrawEvenOddNative(canvas, cache.ring.data(), cache.n, pad,
                        FILL_STENCIL, 0,
                        OUTLINE_STENCIL | CLEARANCE_STENCIL);
    }

    DrawOutline(airspace);
    return true;
  }

  void VisitPolygon(const AirspacePolygon &airspace) {
    if (PaintGeoPolygon(airspace))
      return;

    const bool skip_triangulate =
      use_even_odd ||
      settings.fill_mode == AirspaceRendererSettings::FillMode::NONE;
    if (!owner.PrepareCachedPolygon(*this, airspace, skip_triangulate))
      return;

    const bool use_polygon_even_odd =
      use_even_odd && num_triangle_indices < 3 &&
      num_raster_points <= MAX_AIRSPACE_VERTICES;

    if (!warning_manager.IsAcked(airspace) &&
        area_fill && SetupInterior(airspace)) {
      if (use_polygon_even_odd) {
        const GLEnable<GL_STENCIL_TEST> stencil;
        const GLEnable<GL_BLEND> blend;
        DrawEvenOddPolygon(canvas, raster_points.data(), num_raster_points,
                           FILL_STENCIL, 0, OUTLINE_STENCIL);
      } else if (use_outline_stencil) {
        const GLEnable<GL_STENCIL_TEST> stencil;
        const GLEnable<GL_BLEND> blend;
        DrawPrepared();
      } else {
        const GLEnable<GL_BLEND> blend;
        DrawPrepared();
      }
    }

    DrawOutline(airspace);
  }

public:
  void Visit(const AbstractAirspace &airspace) {
    switch (airspace.GetShape()) {
    case AbstractAirspace::Shape::CIRCLE:
      VisitCircle((const AirspaceCircle &)airspace);
      break;

    case AbstractAirspace::Shape::POLYGON:
      VisitPolygon((const AirspacePolygon &)airspace);
      break;
    }
  }

private:
  void DrawOutline(const AbstractAirspace &airspace) noexcept {
    if (!SetupOutline(airspace))
      return;

    /* ClipPolygon inserts view-box edges; stroke the original ring. */
    if (use_outline_stencil) {
      const GLEnable<GL_STENCIL_TEST> stencil;
      DrawPolygonOutline(airspace.GetPoints());
    } else
      DrawPolygonOutline(airspace.GetPoints());
  }

  void DrawOutline(const AbstractAirspace &airspace, PixelPoint center,
                   unsigned radius) noexcept {
    if (!SetupOutline(airspace))
      return;

    if (use_outline_stencil) {
      const GLEnable<GL_STENCIL_TEST> stencil;
      canvas.DrawCircle(center, radius);
    } else
      canvas.DrawCircle(center, radius);
  }

  bool SetupOutline(const AbstractAirspace &airspace) {
    const auto type_or_class = airspace.GetTypeOrClass();
    AirspaceClass as_type_or_class = settings.classes[type_or_class].display
      ? type_or_class : airspace.GetClass();

    if (settings.black_outline)
      canvas.SelectBlackPen();
    else if (settings.classes[as_type_or_class].border_width == 0)
      // Don't draw outlines if border_width == 0
      return false;
    else
      canvas.Select(look.classes[as_type_or_class].border_pen);

    canvas.SelectHollowBrush();

    if (use_outline_stencil) {
      glStencilFunc(GL_ALWAYS, FILL_STENCIL | OUTLINE_STENCIL,
                    FILL_STENCIL | OUTLINE_STENCIL);
      glStencilMask(OUTLINE_STENCIL);
      glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    }

    return true;
  }

  bool SetupInterior(const AbstractAirspace &airspace) {
    const auto type_or_class = airspace.GetTypeOrClass();
    AirspaceClass as_type_or_class = settings.classes[type_or_class].display
      ? type_or_class : airspace.GetClass();
    if (settings.fill_mode == AirspaceRendererSettings::FillMode::NONE)
      return false;

    const AirspaceClassLook &class_look = look.classes[as_type_or_class];

    if (use_outline_stencil) {
      glStencilFunc(GL_EQUAL, 0, OUTLINE_STENCIL);
      glStencilMask(0);
      glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    }

    canvas.Select(Brush(class_look.fill_color.WithAlpha(48)));
    canvas.SelectNullPen();

    return true;
  }
};

static std::size_t
GeoPolyBytes(const AirspaceRenderer::GeoPolyCache &c) noexcept
{
  return std::size_t(c.ring.capacity()) * sizeof(FloatPoint2D) +
    std::size_t(c.padding.capacity()) * sizeof(FloatPoint2D);
}

bool
AirspaceRenderer::EnsureGeoPoly(const AbstractAirspace &airspace,
                                GeoPolyCache *&cache) noexcept
{
  auto it = geo_poly_cache.find(&airspace);
  if (it != geo_poly_cache.end()) {
    if (!FillGeoRing(airspace.GetPoints(), it->second))
      return false;
    cache = &it->second;
    return true;
  }

  GeoPolyCache built;
  if (!FillGeoRing(airspace.GetPoints(), built))
    return false;

  const std::size_t bytes = GeoPolyBytes(built);
  if (bytes > MAX_AIRSPACE_CACHE_BYTES)
    return false;

  it = geo_poly_cache.emplace(&airspace, std::move(built)).first;
  airspace_cache_bytes += GeoPolyBytes(it->second);
  cache = &it->second;
  return true;
}

void
AirspaceRenderer::TrimAirspaceCaches() noexcept
{
  if (airspace_cache_bytes <= MAX_AIRSPACE_CACHE_BYTES)
    return;

  /* Drop geometry that is not in the current candidate set first.
     DrawInternal fills visible_airspaces even on overflow so this
     frame's painted set is kept. */
  if (!visible_airspaces.empty()) {
    std::unordered_set<const AbstractAirspace *> keep;
    keep.reserve(visible_airspaces.size());
    for (const auto &e : visible_airspaces)
      keep.insert(e.airspace);

    for (auto it = geo_poly_cache.begin(); it != geo_poly_cache.end();) {
      if (keep.contains(it->first))
        ++it;
      else {
        airspace_cache_bytes -= GeoPolyBytes(it->second);
        it = geo_poly_cache.erase(it);
      }
    }
    for (auto it = triangle_cache.begin(); it != triangle_cache.end();) {
      if (keep.contains(it->first))
        ++it;
      else {
        airspace_cache_bytes -=
          std::size_t(it->second.indices.capacity()) * sizeof(uint16_t);
        it = triangle_cache.erase(it);
      }
    }
  }

  /* Still over: evict arbitrary remaining entries until under budget. */
  while (airspace_cache_bytes > MAX_AIRSPACE_CACHE_BYTES) {
    if (!geo_poly_cache.empty()) {
      auto it = geo_poly_cache.begin();
      airspace_cache_bytes -= GeoPolyBytes(it->second);
      geo_poly_cache.erase(it);
    } else if (!triangle_cache.empty()) {
      auto it = triangle_cache.begin();
      airspace_cache_bytes -=
        std::size_t(it->second.indices.capacity()) * sizeof(uint16_t);
      triangle_cache.erase(it);
    } else {
      airspace_cache_bytes = 0;
      break;
    }
  }
}

bool
AirspaceRenderer::PrepareCachedPolygon(MapCanvas &canvas,
                                       const AirspacePolygon &airspace,
                                       bool skip_triangulate) noexcept
{
  const auto &points = airspace.GetPoints();
  if (GetMapBenchAirspace() == MapBenchAirspace::Ear)
    return canvas.PreparePolygon(points, skip_triangulate);

  if (skip_triangulate)
    /* View-box clip + even-odd fill.  No O(n²) ear-clip. */
    return canvas.PreparePolygon(points, true);

  auto it = triangle_cache.find(&airspace);
  if (it == triangle_cache.end()) {
    TriangleCacheEntry built;
    built.tried = true;
    built.ok = MapCanvas::BuildTriangleCache(points, built.indices,
                                             built.index_count,
                                             built.vertex_count);
    const std::size_t alone =
      std::size_t(built.indices.capacity()) * sizeof(uint16_t);
    if (alone > MAX_AIRSPACE_CACHE_BYTES)
      /* Too large to retain — draw even-odd without caching. */
      return canvas.PreparePolygon(points, true);

    it = triangle_cache.emplace(&airspace, std::move(built)).first;
    airspace_cache_bytes +=
      std::size_t(it->second.indices.capacity()) * sizeof(uint16_t);
  }

  if (it->second.ok)
    return canvas.PreparePolygon(points, it->second.indices.data(),
                                 it->second.index_count,
                                 it->second.vertex_count);

  /* Degenerate / self-touching: even-odd clip path.  Do not ear-clip
     again every frame. */
  return canvas.PreparePolygon(points, true);
}

static bool
WantAreaFill(const AbstractAirspace &airspace,
             const AirspaceRendererSettings &settings,
             const AirspaceWarningCopy &awc,
             unsigned lod, const GeoQuadrilateral &view) noexcept
{
  if (settings.fill_mode == AirspaceRendererSettings::FillMode::NONE)
    return false;
  if (awc.IsAcked(airspace))
    return false;

  const auto toc = airspace.GetTypeOrClass();
  const AirspaceClass c = settings.classes[toc].display
    ? toc : airspace.GetClass();
  /* Class NONE applies only when the parent mode is not ALL. */
  if (settings.fill_mode != AirspaceRendererSettings::FillMode::ALL &&
      settings.classes[c].fill_mode ==
      AirspaceClassRendererSettings::FillMode::NONE)
    return false;

  const bool warning = awc.HasWarning(airspace) || awc.IsInside(airspace);
  const GeoBounds b = airspace.GetGeoBounds();
  const bool covers = MapLodQuadInside(b, view);
  if (AirspaceLodOutlineOnly(lod, AirspaceIsLargeFeature(airspace),
                             covers, warning))
    return false;

  return true;
}

void
AirspaceRenderer::UpdateVisibleAirspaces(const WindowProjection &projection,
                                         const AirspaceRendererSettings &settings,
                                         const AirspaceWarningCopy &awc,
                                         const AirspacePredicate &visible) noexcept
{
  const unsigned lod = MapLod(projection.GetMapScale());
  const GeoBounds screen = projection.GetScreenBounds();
  const auto view = projection.GetGeoQuadrilateral();

  /* Spatial keys only — altitude / fill / settings are applied each
     draw so a fractional MSL floor crossing cannot keep a stale hide. */
  const bool spatial_hit =
    airspaces->GetSerial() == visible_airspaces_serial &&
    awc.GetSerial() == visible_warning_serial &&
    MapLodQuadInside(visible_bounds, view);

  if (!spatial_hit) {
    /* Reload can reuse AbstractAirspace addresses with new rings. */
    if (airspaces->GetSerial() != visible_airspaces_serial) {
      triangle_cache.clear();
      geo_poly_cache.clear();
      airspace_cache_bytes = 0;
    }

    visible_airspaces_serial = airspaces->GetSerial();
    visible_warning_serial = awc.GetSerial();
    visible_bounds = screen.Scale(VIS_BOUNDS_SCALE);
    visible_airspaces.clear();
    visible_airspaces_overflow = false;

    const auto range =
      airspaces->QueryWithinRange(projection.GetGeoScreenCenter(),
                                  projection.GetScreenDistanceMeters() *
                                  VIS_BOUNDS_SCALE);

    /* Cache in-range airspaces up to the cap.  Past the cap, drop the
       truncated list and paint from the index so a warning beyond
       the 4096th hit is not omitted.  Altitude filtering still runs
       each draw. */
    for (const auto &i : range) {
      if (visible_airspaces.size() >= MAX_VISIBLE_AIRSPACES) {
        visible_airspaces_overflow = true;
        break;
      }
      visible_airspaces.push_back({&i.GetAirspace(), false});
    }
    if (visible_airspaces_overflow)
      visible_airspaces.clear();
  }

  if (!visible_airspaces_overflow)
    for (auto &e : visible_airspaces)
      e.fill = visible(*e.airspace) &&
        WantAreaFill(*e.airspace, settings, awc, lod, view);
}

void
AirspaceRenderer::DrawInternal(Canvas &canvas,
                               const WindowProjection &projection,
                               const AirspaceRendererSettings &settings,
                               const AirspaceWarningCopy &awc,
                               const AirspacePredicate &visible)
{
  UpdateVisibleAirspaces(projection, settings, awc, visible);

  const unsigned lod = MapLod(projection.GetMapScale());
  const auto view = projection.GetGeoQuadrilateral();

  /* Overflow: one unscaled index walk shared by clearance and paint.
     Also fills visible_airspaces so Trim keeps this frame's set. */
  if (visible_airspaces_overflow) {
    visible_airspaces.clear();
    const auto range =
      airspaces->QueryWithinRange(projection.GetGeoScreenCenter(),
                                  projection.GetScreenDistanceMeters());
    for (const auto &i : range) {
      const AbstractAirspace &as = i.GetAirspace();
      if (!visible(as))
        continue;
      visible_airspaces.push_back({
        &as, WantAreaFill(as, settings, awc, lod, view)});
    }
  }

  auto paint = [&](auto &renderer) {
    for (const auto &e : visible_airspaces) {
      if (!visible(*e.airspace))
        continue;
      renderer.SetAreaFill(e.fill);
      renderer.Visit(*e.airspace);
    }
  };

  if (settings.fill_mode == AirspaceRendererSettings::FillMode::NONE) {
    AirspaceFillRenderer renderer(canvas, projection, *this, look, awc,
                                  settings, false, false, false);
    paint(renderer);
    TrimAirspaceCaches();
    return;
  }

  /* Query each draw — a function-static would outlive Android EGL
     surface recreation. */
  GLint stencil_bits = 0;
  glGetIntegerv(GL_STENCIL_BITS, &stencil_bits);
  if (stencil_bits < 0)
    stencil_bits = 0;
  const auto as_bench = GetMapBenchAirspace();
  bool use_even_odd = stencil_bits >= EVEN_ODD_STENCIL_BITS;
  if (as_bench == MapBenchAirspace::Cache ||
      as_bench == MapBenchAirspace::Ear)
    use_even_odd = false;
  const bool use_geo = use_even_odd &&
    as_bench != MapBenchAirspace::Clip;
  const bool use_outline_stencil = stencil_bits >= 2;

  GLStateGuard state_guard;
  if (settings.fill_mode == AirspaceRendererSettings::FillMode::ALL) {
    AirspaceFillRenderer renderer(canvas, projection, *this, look, awc,
                                  settings, use_even_odd, use_geo,
                                  use_outline_stencil);
    paint(renderer);
  } else {
    /* CLEARANCE_STENCIL is bit 3 (four bits).  The cleared-boundary
       ring is bit 4 and needs a fifth. */
    const bool use_cleared_ring = stencil_bits >= 5;
    AirspaceVisitorRenderer renderer(canvas, projection, *this, look, awc,
                                     settings, use_even_odd, use_geo,
                                     use_outline_stencil, use_cleared_ring);

    /* Stamp visible cleared airspaces so the warning fill leaves
       those areas empty.  Needs a fourth stencil bit; bit 2 is
       POLYGON_STENCIL. */
    if (stencil_bits >= 4) {
      for (const auto &e : visible_airspaces) {
        if (!visible(*e.airspace))
          continue;
        renderer.VisitClearance(*e.airspace);
      }
    }

    paint(renderer);
  }

  TrimAirspaceCaches();
}

#endif /* ENABLE_OPENGL */
