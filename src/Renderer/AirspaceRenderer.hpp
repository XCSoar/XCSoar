// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Engine/Airspace/Predicate/AirspacePredicate.hpp"
#include "util/StaticArray.hxx"
#include "Geo/GeoPoint.hpp"

#ifndef ENABLE_OPENGL
#include "TransparentRendererCache.hpp"
#include "util/Serial.hpp"
#else
#include "util/AllocatedArray.hxx"
#include "util/Serial.hpp"
#include "Math/Point2D.hpp"
#include "Geo/GeoBounds.hpp"
#include <cstdint>
#include <unordered_map>
#include <vector>
#endif

struct AirspaceLook;
struct MoreData;
struct DerivedInfo;
struct AirspaceComputerSettings;
struct AirspaceRendererSettings;
class AbstractAirspace;
class AirspacePolygon;
class Airspaces;
class ProtectedAirspaceWarningManager;
class AirspaceWarningCopy;
class Canvas;
class WindowProjection;
class MapCanvas;

class AirspaceRenderer
{
  const AirspaceLook &look;

  const Airspaces *airspaces = nullptr;
  const ProtectedAirspaceWarningManager *warning_manager = nullptr;

  StaticArray<GeoPoint,32> intersections;

#ifndef ENABLE_OPENGL
  /**
   * This object caches the airspace fill.  This avoids drawing it
   * again and again each frame when nothing has changed.
   */
  TransparentRendererCache fill_cache;

  Serial last_warning_serial;
#else
  /**
   * Geographic ear-clip indices per airspace.  Pan only reprojects.
   * A failed clip is remembered so we do not retry every frame.
   */
  struct TriangleCacheEntry {
    AllocatedArray<uint16_t> indices;
    unsigned index_count = 0;
    unsigned vertex_count = 0;
    bool tried = false;
    bool ok = false;
  };

  std::unordered_map<const AbstractAirspace *, TriangleCacheEntry>
    triangle_cache;

public:
  /**
   * Ring in native lon/lat offsets from #origin.  Drawn with
   * #ToGLM so pan/rotate does not ClipPolygon or ear-clip.
   */
  struct GeoPolyCache {
    GeoPoint origin = GeoPoint::Invalid();
    AllocatedArray<FloatPoint2D> ring;
    unsigned n = 0;
    AllocatedArray<FloatPoint2D> padding;
    unsigned padding_n = 0;
    double pad_scale = 0;
    double pad_cos = 0;
  };

  struct VisibleAirspace {
    const AbstractAirspace *airspace = nullptr;
    bool fill = true;
  };

private:
  std::unordered_map<const AbstractAirspace *, GeoPolyCache>
    geo_poly_cache;

  /** Running resident size of #geo_poly_cache + #triangle_cache. */
  std::size_t airspace_cache_bytes = 0;

  std::vector<VisibleAirspace> visible_airspaces;
  GeoBounds visible_bounds = GeoBounds::Invalid();
  Serial visible_airspaces_serial;
  Serial visible_warning_serial;

  /**
   * True when the in-range query exceeded #MAX_VISIBLE_AIRSPACES.
   * Paint then walks the airspace index each draw so a warning past
   * the cap is not dropped by a truncated candidate list.
   */
  bool visible_airspaces_overflow = false;

  static constexpr double VIS_BOUNDS_SCALE = 2;

  /**
   * Cap on cached in-range paint candidates.  Each entry is a pointer
   * plus a fill flag (about 16 bytes); 4096 entries are about 64 KiB.
   * Past this count, #visible_airspaces_overflow forces an uncached
   * index walk instead of truncating.
   */
  static constexpr unsigned MAX_VISIBLE_AIRSPACES = 4096;
#endif

public:
  AirspaceRenderer(const AirspaceLook &_look)
    :look(_look) {}

  const AirspaceLook &GetLook() const {
    return look;
  }

  const Airspaces *GetAirspaces() const {
    return airspaces;
  }

  const ProtectedAirspaceWarningManager *GetWarningManager() const {
    return warning_manager;
  }

  void SetAirspaces(const Airspaces *_airspaces) {
    if (airspaces != _airspaces)
      Flush();
    airspaces = _airspaces;
  }

  void SetAirspaceWarnings(const ProtectedAirspaceWarningManager *_warning_manager) {
    warning_manager = _warning_manager;
  }

  void Clear() {
    airspaces = nullptr;
    warning_manager = nullptr;
    Flush();
  }

  void Flush() {
#ifndef ENABLE_OPENGL
    fill_cache.Invalidate();
#else
    triangle_cache.clear();
    geo_poly_cache.clear();
    airspace_cache_bytes = 0;
    visible_airspaces.clear();
    visible_airspaces.shrink_to_fit();
    visible_airspaces_overflow = false;
    visible_bounds = GeoBounds::Invalid();
#endif
  }

#ifdef ENABLE_OPENGL
  /**
   * Shared resident size for #geo_poly_cache and #triangle_cache.
   * A full #MAX_AIRSPACE_VERTICES ring is about 0.5 MiB; thick-pen
   * padding at 12× is about 6 MiB more.  Sixteen megabytes holds a
   * handful of dense rings without retaining a whole country's
   * airspace file across a long pan.
   */
  static constexpr std::size_t MAX_AIRSPACE_CACHE_BYTES = 16u << 20;

  bool PrepareCachedPolygon(MapCanvas &canvas,
                            const AirspacePolygon &airspace,
                            bool skip_triangulate) noexcept;

  /**
   * Fill or reuse the geographic ring for @p airspace.  Failed fills
   * do not leave empty map entries.  Updates #airspace_cache_bytes.
   */
  [[nodiscard]] bool
  EnsureGeoPoly(const AbstractAirspace &airspace,
                GeoPolyCache *&cache) noexcept;

  [[nodiscard]] bool
  HasGeoPoly(const AbstractAirspace &airspace) const noexcept {
    return geo_poly_cache.find(&airspace) != geo_poly_cache.end();
  }

  /** Adjust #airspace_cache_bytes after padding capacity changes. */
  void AdjustCacheBytes(std::size_t old_bytes,
                        std::size_t new_bytes) noexcept {
    if (old_bytes > airspace_cache_bytes)
      airspace_cache_bytes = 0;
    else
      airspace_cache_bytes -= old_bytes;
    airspace_cache_bytes += new_bytes;
  }

  /** Drop cold / oversized polygon geometry to stay under the cap. */
  void TrimAirspaceCaches() noexcept;

  void UpdateVisibleAirspaces(const WindowProjection &projection,
                              const AirspaceRendererSettings &settings,
                              const AirspaceWarningCopy &awc,
                              const AirspacePredicate &visible) noexcept;
#endif

private:
#ifndef ENABLE_OPENGL
  bool DrawFill(Canvas &buffer_canvas, Canvas &stencil_canvas,
                const WindowProjection &projection,
                const AirspaceRendererSettings &settings,
                const AirspaceWarningCopy &awc,
                const AirspacePredicate &visible);

  void DrawFillCached(Canvas &canvas,
                      Canvas &stencil_canvas,
                      const WindowProjection &projection,
                      const AirspaceRendererSettings &settings,
                      const AirspaceWarningCopy &awc,
                      const AirspacePredicate &visible);

  void DrawOutline(Canvas &canvas,
                   const WindowProjection &projection,
                   const AirspaceRendererSettings &settings,
                   const AirspacePredicate &visible) const;
#endif

  void DrawInternal(Canvas &canvas,
#ifndef ENABLE_OPENGL
                    Canvas &stencil_canvas,
#endif
                    const WindowProjection &projection,
                    const AirspaceRendererSettings &settings,
                    const AirspaceWarningCopy &awc,
                    const AirspacePredicate &visible);

public:
  /**
   * Draw airspaces selected by the given #AirspacePredicate.
   */
  void Draw(Canvas &canvas,
#ifndef ENABLE_OPENGL
            Canvas &stencil_canvas,
#endif
            const WindowProjection &projection,
            const AirspaceRendererSettings &settings,
            const AirspaceWarningCopy &awc,
            const AirspacePredicate &visible);

  /**
   * Draw all airspaces.
   */
  void Draw(Canvas &canvas,
#ifndef ENABLE_OPENGL
            Canvas &stencil_canvas,
#endif
            const WindowProjection &projection,
            const AirspaceRendererSettings &settings);

  /**
   * Draw airspaces that are visible according to standard rules.
   */
  void Draw(Canvas &canvas,
#ifndef ENABLE_OPENGL
            Canvas &stencil_canvas,
#endif
            const WindowProjection &projection,
            const MoreData &basic, const DerivedInfo &calculated,
            const AirspaceComputerSettings &computer_settings,
            const AirspaceRendererSettings &settings);

  void DrawIntersections(Canvas &canvas,
                         const WindowProjection &projection) const;
};
