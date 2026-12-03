// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/canvas/Pen.hpp"
#include "ui/canvas/Icon.hpp"
#include "util/Serial.hpp"
#include "Geo/GeoBounds.hpp"

#ifdef ENABLE_OPENGL
#else
#include "ui/canvas/Brush.hpp"
#include "Topography/ShapeRenderer.hpp"
#endif

#include <memory>
#include <vector>
#include <cstdint>

class TopographyFile;
class Canvas;
class GLArrayBuffer;
class WindowProjection;
class LabelBlock;
class XShape;
struct GeoPoint;
struct TopographyLook;
struct ScopeVertexPointer;

/**
 * Class used to manage and render vector topography layers
 */
class TopographyFileRenderer final
{
  const TopographyFile &file;

  const TopographyLook &look;

#ifndef ENABLE_OPENGL
  mutable ShapeRenderer shape_renderer;
#endif

  Pen pen;

#ifndef ENABLE_OPENGL
  Brush brush;
#endif

  MaskedIcon icon;

  Serial visible_serial;
  GeoBounds visible_bounds = GeoBounds::Invalid();

  /**
   * #MapLod() used to build #visible_shapes.  In-band pinch and
   * rotate keep the list; a band change rebuilds.
   */
  unsigned visible_lod = ~0u;

  std::vector<const XShape *> visible_shapes, visible_labels;

  std::vector<GeoPoint> visible_points;

#ifdef ENABLE_OPENGL
  std::unique_ptr<GLArrayBuffer> array_buffer;
  Serial array_buffer_serial;

  /**
   * Expanded (or MultiDraw) index lists for the current VBO and
   * visible set.  Reused while panning inside the 2× cache.
   */
public:
  struct CachedWindow {
    unsigned window_base = 0;
    std::vector<uint16_t> lines, fills;
    std::vector<int> line_counts, fill_counts;
  };
private:
  std::vector<CachedWindow> draw_windows;
  unsigned draw_cache_thinning = ~0u;
  bool draw_cache_valid = false;
  /** True when #draw_windows was built with lines taken from the band mesh. */
  bool draw_cache_line_mesh = false;

  struct LineMeshWindow {
    unsigned base = 0;
    std::vector<uint16_t> indices;
  };

  std::unique_ptr<GLArrayBuffer> line_mesh_buffer;
  std::vector<LineMeshWindow> line_mesh_windows;
  Serial line_mesh_serial;
  unsigned line_mesh_level = ~0u;

  /**
   * Upload the band mesh if needed and draw it.
   * @return false when this band has no mesh yet
   */
  bool DrawPreparedLines(ScopeVertexPointer &vp, unsigned level,
                         unsigned &line_draws) noexcept;
#endif

public:
  TopographyFileRenderer(const TopographyFile &file,
                         const TopographyLook &look) noexcept;

  TopographyFileRenderer(const TopographyFileRenderer &) = delete;

  ~TopographyFileRenderer() noexcept;

  const TopographyFile &GetFile() const noexcept {
    return file;
  }

  std::size_t GetVisibleShapeCount() const noexcept {
    return visible_shapes.size();
  }

  std::size_t GetVisiblePointCount() const noexcept {
    return visible_points.size();
  }

  std::size_t GetVisibleLabelCount() const noexcept {
    return visible_labels.size();
  }

  /**
   * Paints the polygons, lines and points/icons in the TopographyFile
   * @param canvas The canvas to paint on
   * @param bitmap_canvas Temporary canvas for the icon
   * @param projection
   */
  void Paint(Canvas &canvas, const WindowProjection &projection) noexcept;

  /**
   * Paints a topography label if the space is available in the LabelBlock
   * @param canvas The canvas to paint on
   * @param projection
   * @param label_block The LabelBlock class to use for decluttering
   * @param settings_map
   */
  void PaintLabels(Canvas &canvas, const WindowProjection &projection,
                   LabelBlock &label_block) noexcept;

private:
  /** @return true if the visible-shape cache was rebuilt */
  bool UpdateVisibleShapes(const WindowProjection &projection) noexcept;

#ifdef ENABLE_OPENGL
  bool UpdateArrayBuffer() noexcept;
#endif

  void PaintPoints(Canvas &canvas, const WindowProjection &projection) noexcept;
};

#ifdef ENABLE_OPENGL
struct TopographyLayerVtx {
  const char *name;
  unsigned vertices;
};

void TopographyGpuStatsBeginDraw() noexcept;
void TopographyGpuStatsEndDraw(const WindowProjection &projection) noexcept;
void TopographyGpuStatsAddLabels(unsigned cpu_us) noexcept;

/** Drop retained layer-name pointers after TopographyStore::Reset(). */
void TopographyGpuStatsClearLast() noexcept;

/** Indices submitted and fill primitives in the last Draw(). */
unsigned GetLastTopographyVertexCount() noexcept;
unsigned GetLastTopographyPolygonCount() noexcept;

/** Layers of the last Draw(), most vertices first. */
unsigned GetLastTopographyLayerVtxCount() noexcept;
const TopographyLayerVtx *GetLastTopographyLayerVtx() noexcept;
#endif
