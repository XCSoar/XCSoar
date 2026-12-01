// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "util/AllocatedArray.hxx"
#include "Computer/TraceComputer.hpp"
#include "Engine/Trace/DriftTerms.hpp"
#include "Engine/Trace/Point.hpp"
#include "Engine/Trace/Vector.hpp"
#include "Geo/GeoBounds.hpp"
#include "MapSettings.hpp"
#include "ui/dim/Point.hpp"
#include "time/Stamp.hpp"
#include "util/Serial.hpp"

#ifdef ENABLE_OPENGL
#include "ui/canvas/opengl/RoundLines.hpp"
#endif

#include <utility>
#include <vector>

struct BulkPixelPoint;
class Canvas;
class Pen;
class TraceComputer;
class Projection;
class WindowProjection;
class ContestTraceVector;
struct ContestTracePoint;
struct TrailLook;
struct NMEAInfo;
struct DerivedInfo;
struct TrailSettings;

/**
 * Trail renderer
 * renders the trail of past position fixes on the map
 * includes filter for coarse-graining trail in LoadTrace
 */
class TrailRenderer {
  struct TrailPointData {
    PixelPoint point;
    double value{};
    TracePoint::Time time{};
  };

  using DriftTerms = TraceDriftTerms;

  /** Undrifted geo sample with metadata for per-frame drift projection. */
  struct CachedPathPoint {
    GeoPoint geo;
    DriftTerms drift;
  };

  /** Geo path with a single trail colour index (projected at draw time). */
  struct CachedColourRun {
    unsigned color_index{};
    std::vector<CachedPathPoint> points;
    /** The time of the fix that ends this run's leg, for the fade. */
    TracePoint::Time time{};
  };

  /** Tessellated, coloured geometry for one completed GPS leg. */
  struct CachedTrailSegment {
    std::vector<CachedColourRun> colour_runs;
  };

  /** Projection state that affects tessellation or visible trail query. */
  struct TrailDrawFingerprint {
    double scale_px_per_m{};
    GeoBounds query_bounds{};
    double color_min{};
    double color_max{};
    TrailSettings::Type settings_type{};

    [[gnu::pure]]
    bool operator==(const TrailDrawFingerprint &other) const noexcept;
  };

  /** Precomputed reciprocals for vario/altitude → colour index. */
  struct ColorScale {
    double neg_inv_min{};
    double inv_max{};
    double alt_inv_range{};
    double alt_min{};
    bool is_altitude{};

    [[gnu::pure]]
    unsigned Index(double value) const noexcept;

    static ColorScale FromMinMax(TrailSettings::Type type,
                                 double value_min,
                                 double value_max) noexcept;
  };

  const TrailLook &look;

  TracePointVector trace;
  std::vector<TrailVarioSample> merge_vario_samples;
  AllocatedArray<BulkPixelPoint> points;

  /**
   * Time-windowed store copy (no viewport filter).  Spatial filter runs
   * locally into #trace so pan/zoom need not re-walk the store under lock.
   */
  TracePointVector history;
  std::vector<TrailVarioSample> history_vario;
  bool history_valid = false;
  std::chrono::duration<unsigned> history_min_time{};
  Serial history_append_serial{};
  Serial history_modify_serial{};
  TrailQuery last_query{};

  /** Reused each Draw() to avoid per-frame heap allocations. */
  std::vector<TrailPointData> valid_points;
  std::vector<PixelPoint> interpolated;
  /** Segment parameter u in [0,1] → vario for merge-vario colouring. */
  std::vector<std::pair<double, double>> vario_breakpoints;

  std::vector<CachedTrailSegment> segment_cache;
  Serial synced_append_serial;
  Serial synced_modify_serial;
  Serial cache_append_serial;
  Serial cache_modify_serial;
  TrailDrawFingerprint fingerprint{};
  size_t merge_sample_search_index{};
  /** Keep completed-segment drift stable between GPS trace updates. */
  TimeStamp stable_drift_time{TimeStamp::Undefined()};

#ifdef ENABLE_OPENGL
  /** the faded trail per fade level and colour, reused each Draw() */
  std::vector<RoundLines> faded_lines;
#endif

  /** the netto vario at the ends of the colour scale of the last
      trail drawn [m/s] */
  std::pair<double, double> vario_range{-2.0, 0.75};

public:
  /** Per-Draw work counters for harness / StopWatch breakdown. */
  struct DrawStats {
    unsigned points = 0;
    unsigned legs = 0;
    unsigned sync_refilter = 0;
    unsigned cache_full_rebuild = 0;
    unsigned cache_append_legs = 0;
    unsigned projected_pts = 0;
    unsigned dots = 0;
    /** OpenGL ribbon path: one triangle-strip draw per colour run. */
    unsigned ribbon_strip_draws = 0;
    /** Legacy ribbon path: one filled quad per segment. */
    unsigned ribbon_quad_draws = 0;

    void Reset() noexcept {
      *this = {};
    }

    void Add(const DrawStats &o) noexcept {
      points += o.points;
      legs += o.legs;
      sync_refilter += o.sync_refilter;
      cache_full_rebuild += o.cache_full_rebuild;
      cache_append_legs += o.cache_append_legs;
      projected_pts += o.projected_pts;
      dots += o.dots;
      ribbon_strip_draws += o.ribbon_strip_draws;
      ribbon_quad_draws += o.ribbon_quad_draws;
    }
  };

private:
  DrawStats last_draw_stats{};

public:
  TrailRenderer(const TrailLook &_look) noexcept:look(_look) {}

  [[nodiscard]]
  const DrawStats &GetLastDrawStats() const noexcept {
    return last_draw_stats;
  }

  void ResetDrawStats() noexcept {
    last_draw_stats.Reset();
  }

  /**
   * Load the full trace into this object.
   */
  bool LoadTrace(const TraceComputer &trace_computer) noexcept;

  /**
   * Load a filtered trace into this object.
   */
  bool LoadTrace(const TraceComputer &trace_computer,
                 TimeStamp min_time,
                 const WindowProjection &projection) noexcept;

  [[gnu::pure]]
  static TrailQuery MakeTrailQuery(TimeStamp min_time,
                                   const WindowProjection &projection) noexcept;

  void ScanBounds(GeoBounds &bounds) const noexcept {
    trace.ScanBounds(bounds);
  }

  void Draw(Canvas &canvas, const TraceComputer &trace_computer,
            const WindowProjection &projection,
            TimeStamp min_time,
            bool enable_traildrift, bool enable_fade,
            PixelPoint pos, const NMEAInfo &basic,
            const DerivedInfo &calculated,
            const TrailSettings &settings) noexcept;

  /**
   * Draw the trace that was obtained by LoadTrace() with the trace pen.
   */
  void Draw(Canvas &canvas, const WindowProjection &projection) noexcept;

  void Draw(Canvas &canvas, const TraceComputer &trace_computer,
            const WindowProjection &projection,
            TimeStamp min_time={}) noexcept;

  [[gnu::malloc]]
  BulkPixelPoint *Prepare(unsigned n) noexcept;

  void DrawPreparedPolyline(Canvas &canvas, unsigned n) noexcept;
  void DrawPreparedPolygon(Canvas &canvas, unsigned n) noexcept;

  /**
   * Draw a ContestTraceVector.  The caller must select a Pen.
   */
  void DrawTraceVector(Canvas &canvas, const Projection &projection,
                       const ContestTraceVector &trace) noexcept;

  /**
   * Draw a triangle described by trace index 1..3; expected trace
   * size is 5 (0=start, 4=finish).
   */
  void DrawTriangle(Canvas &canvas, const Projection &projection,
                    const ContestTraceVector &trace) noexcept;

private:
  const Pen &GetTrailPen(unsigned color_index,
                         bool scaled_trail) const noexcept;

  void SelectTrailPen(Canvas &canvas, unsigned color_index,
                      bool scaled_trail) const noexcept;

  void DrawColourPolyline(Canvas &canvas, unsigned color_index,
                          TrailSettings::Type type,
                          bool scaled_trail,
                          const std::vector<PixelPoint> &pts,
                          size_t first, size_t last) noexcept;

  void DrawRibbonPolyline(Canvas &canvas, unsigned color_index,
                          const BulkPixelPoint *pts, unsigned n,
                          unsigned fade=0) noexcept;

  void DrawCachedSegments(Canvas &canvas,
                          const WindowProjection &projection,
                          TrailSettings::Type type,
                          bool scaled_trail,
                          bool enable_traildrift,
                          const GeoPoint &traildrift,
                          TimeStamp drift_now,
                          const std::vector<CachedTrailSegment> &segments,
                          bool fade,
                          TracePoint::Time now) noexcept;

  [[gnu::pure]]
  static PixelPoint ProjectCachedPathPoint(const CachedPathPoint &p,
                                           const WindowProjection &projection,
                                           bool enable_traildrift,
                                           const GeoPoint &traildrift,
                                           TimeStamp drift_now) noexcept;

  static void ProjectCachedColourRun(const CachedColourRun &run,
                                     size_t start_index,
                                     const WindowProjection &projection,
                                     bool enable_traildrift,
                                     const GeoPoint &traildrift,
                                     TimeStamp drift_now,
                                     BulkPixelPoint *buffer,
                                     unsigned &n,
                                     bool simplify_projected) noexcept;

  void DrawVarioColouredPolyline(Canvas &canvas,
                                 const std::vector<PixelPoint> &pts,
                                 TrailSettings::Type type,
                                 const TrailPointData &prev_data,
                                 const TrailPointData &curr_data,
                                 const ColorScale &color_scale,
                                 bool scaled_trail,
                                 bool use_merge_vario,
                                 unsigned num_pieces) noexcept;

  static void AppendColourRun(std::vector<CachedColourRun> &runs,
                              unsigned color_index,
                              const CachedPathPoint &pt) noexcept;

  [[gnu::pure]]
  static CachedPathPoint LerpCachedPathPoint(const GeoPoint &g0,
                                             const GeoPoint &g1,
                                             const DriftTerms &d0,
                                             const DriftTerms &d1,
                                             double u) noexcept;

  void BuildDirectColourRuns(double prev_value, double curr_value,
                             const GeoPoint &prev_geo,
                             const GeoPoint &curr_geo,
                             const DriftTerms &prev_drift,
                             const DriftTerms &curr_drift,
                             const std::vector<PixelPoint> &segment_pts,
                             TrailSettings::Type type,
                             const ColorScale &color_scale,
                             bool use_merge_vario,
                             std::vector<CachedColourRun> &runs) noexcept;

  void BuildSmoothColourRuns(const GeoPoint &g0, const GeoPoint &g1,
                             const GeoPoint &g2, const GeoPoint &g3,
                             const DriftTerms &d0, const DriftTerms &d1,
                             const DriftTerms &d2, const DriftTerms &d3,
                             unsigned num_segments,
                             double prev_value, double curr_value,
                             TrailSettings::Type type,
                             const ColorScale &color_scale,
                             bool use_merge_vario,
                             std::vector<CachedColourRun> &runs) noexcept;

  bool SyncTrace(const TraceComputer &trace_computer,
                 const TrailQuery &query) noexcept;

  void InvalidateHistory() noexcept;
  void InvalidateSegmentCache() noexcept;

  void RefilterTraceFromHistory(const TrailSpatialFilter &filter) noexcept;

  [[gnu::pure]]
  static bool TrailQueryViewEqual(const TrailQuery &a,
                                  const TrailQuery &b) noexcept;

  void UpdateSegmentCache(const WindowProjection &projection,
                          TrailSettings::Type type,
                          const ColorScale &color_scale,
                          bool use_smoothing,
                          unsigned num_segments,
                          size_t first_smoothed_point,
                          size_t from_leg,
                          bool rebuild) noexcept;

  void MergeAdjacentColourRuns(std::vector<CachedColourRun> &runs) noexcept;

  void BuildCachedSegment(const WindowProjection &projection,
                          size_t leg_index,
                          TrailSettings::Type type,
                          const ColorScale &color_scale,
                          bool use_smoothing,
                          unsigned num_segments,
                          size_t first_smoothed_point,
                          size_t &merge_sample_index,
                          CachedTrailSegment &dest) noexcept;

  void DrawOpenLeg(Canvas &canvas,
                   const TrailSettings &settings,
                   const ColorScale &color_scale,
                   bool scaled_trail,
                   const NMEAInfo &basic,
                   PixelPoint aircraft_pos) noexcept;

  void DrawTraceVector(Canvas &canvas, const Projection &projection,
                       const TracePointVector &trace) noexcept;
};
