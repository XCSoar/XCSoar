// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TrailRenderer.hpp"
#include "Look/TrailLook.hpp"
#include "ui/canvas/Canvas.hpp"
#include "NMEA/Info.hpp"
#include "NMEA/Derived.hpp"
#include "MapSettings.hpp"
#include "Computer/TraceComputer.hpp"
#include "Projection/WindowProjection.hpp"
#include "Geo/Math.hpp"
#include "Geo/GeoBounds.hpp"
#include "Engine/Contest/ContestTrace.hpp"
#include "Screen/Layout.hpp"

#ifdef ENABLE_OPENGL
#include "ui/canvas/opengl/Program.hpp"
#include "ui/canvas/opengl/Scope.hpp"
#include "ui/canvas/opengl/Shaders.hpp"
#include "ui/canvas/opengl/Triangulate.hpp"
#include "ui/canvas/opengl/VertexPointer.hpp"
#include "util/AllocatedArray.hxx"
#endif

#include <algorithm>
#include <new>
#include <utility>
#include <vector>
#include <cmath>

static constexpr double TRAIL_ZOOMED_OUT_MAP_SCALE = 6000;
static constexpr double TRAIL_BOUNDS_SCALE = 4.;

/**
 * On-screen spacing between kept trail fixes, in pixels (v7.44 used 3).
 * Do not use Layout::PtScale here: on phones that becomes 10–100 px and
 * circling vertices jump as the thinning lattice walks (#2948).
 */
static constexpr int TRAIL_SPACING_PX = 3;

namespace {

/**
 * Merge-vario samples in the half-open GPS interval [t0, t1).
 * \a search_from advances monotonically across successive segments.
 */
struct MergeSampleRange {
  size_t begin{};
  size_t end{}; /* one past the last sample in range */
};

static MergeSampleRange
FindMergeSamplesBetween(TracePoint::Time t0, TracePoint::Time t1,
                        const std::vector<TrailVarioSample> &samples,
                        size_t &search_from) noexcept
{
  while (search_from < samples.size() && samples[search_from].time < t0)
    ++search_from;

  const size_t begin = search_from;
  while (search_from < samples.size() && samples[search_from].time < t1)
    ++search_from;

  return {begin, search_from};
}

[[gnu::pure]]
static size_t
FindMergeSampleIndexAtOrAfter(
    TracePoint::Time time,
    const std::vector<TrailVarioSample> &samples) noexcept
{
  return std::lower_bound(samples.begin(), samples.end(), time,
                          [](const TrailVarioSample &sample,
                             TracePoint::Time t) noexcept {
                            return sample.time < t;
                          }) - samples.begin();
}

void
BuildVarioBreakpoints(TracePoint::Time t0, double v0,
                      TracePoint::Time t1, double v1,
                      const std::vector<TrailVarioSample> &samples,
                      size_t &merge_sample_index,
                      std::vector<std::pair<double, double>> &bps) noexcept
{
  bps.clear();
  if (!(t1 > t0))
    return;

  const MergeSampleRange range =
    FindMergeSamplesBetween(t0, t1, samples, merge_sample_index);

  const size_t n = range.end - range.begin;
  bps.reserve(n + 2);
  bps.emplace_back(0., v0);
  if (n == 0) {
    bps.emplace_back(1., v1);
    return;
  }

  const double dt = (double)(t1 - t0).count();

  auto sample_u = [&](size_t i) noexcept -> double {
    if (dt > 0.)
      return (double)(samples[range.begin + i].time - t0).count() / dt;
    return (double)(i + 1) / (double)(n + 1);
  };

  double u_prev = 0.;
  for (size_t i = 0; i < n; ) {
    const double u_i = sample_u(i);
    size_t j = i + 1;
    while (j < n && sample_u(j) == u_i)
      ++j;

    const double u_right = (j < n) ? sample_u(j) : 1.;
    const size_t m = j - i;
    const double u_left = u_prev;
    for (size_t k = i; k < j; ++k) {
      const double u = (m > 1)
        ? u_left + (u_right - u_left) * (double)(k - i + 1) / (double)(m + 1)
        : u_i;
      bps.emplace_back(u, (double)samples[range.begin + k].vario);
      u_prev = u;
    }
    i = j;
  }

  bps.emplace_back(1., v1);
}

[[gnu::pure]]
double
LookupVarioAtU(double u,
               const std::vector<std::pair<double, double>> &bps) noexcept
{
  if (bps.empty())
    return 0;
  if (u <= bps.front().first)
    return bps.front().second;
  if (u >= bps.back().first)
    return bps.back().second;

  const auto it = std::upper_bound(bps.begin(), bps.end(), u,
                                   [](double u, const auto &bp) {
                                     return u < bp.first;
                                   });
  const auto &b = *it;
  const auto &a = *std::prev(it);
  const double du = b.first - a.first;
  if (du <= 0.)
    return b.second;
  const double t = (u - a.first) / du;
  return a.second * (1. - t) + b.second * t;
}

[[gnu::const]]
static bool
IsVarioDotsOnlyMode(TrailSettings::Type type) noexcept
{
  return type == TrailSettings::Type::VARIO_1_DOTS ||
    type == TrailSettings::Type::VARIO_2_DOTS;
}

[[gnu::const]]
static bool
IsVarioLineMode(TrailSettings::Type type) noexcept
{
  return type == TrailSettings::Type::VARIO_1 ||
    type == TrailSettings::Type::VARIO_2;
}

[[gnu::pure]]
static double
InterpolatePieceValue(TrailSettings::Type type,
                      double prev_value,
                      double curr_value,
                      unsigned piece_index,
                      double piece_count,
                      bool use_merge_vario,
                      const std::vector<std::pair<double, double>> &bps) noexcept
{
  if (type == TrailSettings::Type::ALTITUDE) {
    const double t = (piece_index + 1) / piece_count;
    return prev_value * (1.0 - t) + curr_value * t;
  }

  if (use_merge_vario && !bps.empty()) {
    const double u = (piece_index + 0.5) / piece_count;
    return LookupVarioAtU(u, bps);
  }

  const double t = (piece_index + 1) / piece_count;
  return prev_value * (1.0 - t) + curr_value * t;
}

struct CatmullRomWeights {
  double c0, c1, c2, c3;
};

[[gnu::const]]
static CatmullRomWeights
ComputeCatmullRomWeights(double t) noexcept
{
  const double t2 = t * t;
  const double t3 = t2 * t;
  return {
    -0.5 * t3 + t2 - 0.5 * t,
    1.5 * t3 - 2.5 * t2 + 1.0,
    -1.5 * t3 + 2.0 * t2 + 0.5 * t,
    0.5 * t3 - 0.5 * t2,
  };
}

/**
 * Target on-screen spacing between kept fixes, in pixels.
 * Metres come from WindowProjection::DistancePixelsToMeters in
 * MakeTrailQuery.
 */
[[gnu::const]]
static int
GetTrailSpacingPixels() noexcept
{
  return TRAIL_SPACING_PX;
}

/** Max number of recent trace points that receive Catmull-Rom smoothing. */
static constexpr size_t MAX_SMOOTHED_TRAIL_POINTS = 180;

/**
 * Fixed Catmull-Rom sub-divisions per GPS leg in the smoothed tail.
 * Constant across zoom levels for visual consistency and bounded cost.
 */
static constexpr unsigned TRAIL_SMOOTH_SEGMENTS = 4;

[[gnu::const]]
static size_t
GetFirstSmoothedPointIndex(size_t point_count) noexcept
{
  return point_count > MAX_SMOOTHED_TRAIL_POINTS
    ? point_count - MAX_SMOOTHED_TRAIL_POINTS
    : 0;
}

[[gnu::pure]]
static bool
UseTrailSmoothing(TrailSettings::Type type, double map_scale) noexcept
{
  if (IsVarioDotsOnlyMode(type) || map_scale > TRAIL_ZOOMED_OUT_MAP_SCALE)
    return false;

  return true;
}

[[gnu::const]]
static bool
UseRibbonTrail(TrailSettings::Type type, bool scaled_trail) noexcept
{
  return scaled_trail && IsVarioLineMode(type);
}

#ifndef ENABLE_OPENGL
[[gnu::const]]
static PixelPoint
RoundRibbonPoint(double x, double y) noexcept
{
  return {int(std::lround(x)), int(std::lround(y))};
}
#endif

[[gnu::pure]]
static bool
IsLowDpiTrail() noexcept
{
  return Layout::min_screen_pixels <= TrailLook::LOW_DPI_TRAIL_SCREEN_PX;
}

static void
AppendFilteredTrailPoint(BulkPixelPoint *buffer, unsigned &n,
                         PixelPoint pt, bool simplify) noexcept
{
  if (n > 0 && pt.x == buffer[n - 1].x && pt.y == buffer[n - 1].y)
    return;

  if (simplify && n >= 2) {
    const auto &a = buffer[n - 2];
    const auto &b = buffer[n - 1];

    if (std::abs(pt.x - a.x) <= 1 && std::abs(pt.y - a.y) <= 1) {
      buffer[n - 1] = pt;
      return;
    }

    if ((a.x == b.x && b.x == pt.x) || (a.y == b.y && b.y == pt.y)) {
      buffer[n - 1] = pt;
      return;
    }
  }

  buffer[n++] = pt;
}

[[gnu::pure]]
static double
GetRibbonWidth(const TrailLook &look, unsigned color_index) noexcept
{
  const unsigned min_width = look.trail_widths[0];
  const unsigned width = look.trail_widths[color_index];

  if (width <= min_width)
    return min_width;

  const double extra_factor = IsLowDpiTrail() ? 0.5 : 1.0;
  return min_width + (width - min_width) * extra_factor;
}

[[gnu::pure]]
static double
GetRibbonHalfWidth(const TrailLook &look, unsigned color_index) noexcept
{
  return std::max(1., GetRibbonWidth(look, color_index) * 0.5);
}

[[gnu::pure]]
static PixelPoint
LerpPixelPoint(const PixelPoint &a, const PixelPoint &b,
               double u) noexcept
{
  return PixelPoint(
    int(std::lround(a.x + (b.x - a.x) * u)),
    int(std::lround(a.y + (b.y - a.y) * u)));
}

static void
BuildDirectSegmentPoints(const PixelPoint &p1, const PixelPoint &p2,
                         const std::vector<std::pair<double, double>> &bps,
                         bool use_merge_vario,
                         std::vector<PixelPoint> &result) noexcept
{
  result.clear();
  result.push_back(p1);

  if (use_merge_vario && bps.size() > 2) {
    const unsigned pieces = unsigned(bps.size() - 1);
    for (unsigned j = 1; j < pieces; ++j)
      result.push_back(LerpPixelPoint(p1, p2, double(j) / double(pieces)));
  }

  result.push_back(p2);
}

[[gnu::pure]]
static GeoPoint
CatmullRomGeo(const GeoPoint &p0, const GeoPoint &p1,
              const GeoPoint &p2, const GeoPoint &p3,
              double t) noexcept
{
  const CatmullRomWeights c = ComputeCatmullRomWeights(t);

  return GeoPoint(
    Angle::Native(c.c0 * p0.longitude.Native() + c.c1 * p1.longitude.Native() +
                  c.c2 * p2.longitude.Native() + c.c3 * p3.longitude.Native()),
    Angle::Native(c.c0 * p0.latitude.Native() + c.c1 * p1.latitude.Native() +
                  c.c2 * p2.latitude.Native() + c.c3 * p3.latitude.Native()));
}

} // namespace

void
TrailRenderer::MergeAdjacentColourRuns(
    std::vector<CachedColourRun> &runs) noexcept
{
  if (runs.size() < 2)
    return;

  size_t write = 0;
  for (size_t read = 1; read < runs.size(); ++read) {
    if (runs[read].color_index == runs[write].color_index) {
      const auto &src = runs[read].points;
      if (src.empty())
        continue;

      size_t start = 0;
      if (!runs[write].points.empty() &&
          runs[write].points.back().geo == src.front().geo)
        start = 1;

      runs[write].points.insert(runs[write].points.end(),
                                src.begin() + start, src.end());
    } else {
      ++write;
      if (write != read)
        runs[write] = std::move(runs[read]);
    }
  }
  runs.resize(write + 1);
}

bool
TrailRenderer::LoadTrace(const TraceComputer &trace_computer) noexcept
{
  InvalidateHistory();
  InvalidateSegmentCache();
  trace.clear();
  merge_vario_samples.clear();
  try {
    trace_computer.LockedCopySnapshot(trace, merge_vario_samples);
  } catch (const std::bad_alloc &) {
    trace.clear();
    merge_vario_samples.clear();
    return false;
  }
  return !trace.empty();
}

bool
TrailRenderer::LoadTrace(const TraceComputer &trace_computer,
                         TimeStamp min_time,
                         const WindowProjection &projection) noexcept
{
  const TrailQuery query = MakeTrailQuery(min_time, projection);
  return SyncTrace(trace_computer, query);
}

/**
 * Soft cap on drawable trail samples.  Short-edge pixel count, with a
 * floor so a high-DPI phone is not starved (PtScale in the divisor
 * used to drop the budget to ~96 and stride away circling).
 */
[[gnu::pure]]
static unsigned
GetTrailPointBudget() noexcept
{
  return std::clamp(Layout::min_screen_pixels, 1024u, 4096u);
}

TrailQuery
TrailRenderer::MakeTrailQuery(TimeStamp min_time,
                              const WindowProjection &projection) noexcept
{
  TrailQuery query;
  query.min_time = min_time.Cast<std::chrono::duration<unsigned>>();
  query.bounds = projection.GetScreenBounds().Scale(TRAIL_BOUNDS_SCALE);
  query.project_location = projection.GetGeoScreenCenter();
  query.min_distance_m =
    projection.DistancePixelsToMeters(GetTrailSpacingPixels());
  query.point_stride = 1;
  query.max_points = GetTrailPointBudget();
  return query;
}

bool
TrailRenderer::TrailDrawFingerprint::operator==(
    const TrailDrawFingerprint &other) const noexcept
{
  return scale_px_per_m == other.scale_px_per_m &&
    color_min == other.color_min &&
    color_max == other.color_max &&
    settings_type == other.settings_type &&
    query_bounds.GetNorthWest() == other.query_bounds.GetNorthWest() &&
    query_bounds.GetSouthEast() == other.query_bounds.GetSouthEast();
}

void
TrailRenderer::InvalidateHistory() noexcept
{
  history.clear();
  history_vario.clear();
  history_valid = false;
  history_min_time = {};
  last_query = {};
}

void
TrailRenderer::InvalidateSegmentCache() noexcept
{
  segment_cache.clear();
}

bool
TrailRenderer::TrailQueryViewEqual(const TrailQuery &a,
                                   const TrailQuery &b) noexcept
{
  return a.min_distance_m == b.min_distance_m &&
    a.point_stride == b.point_stride &&
    a.max_points == b.max_points &&
    a.project_location == b.project_location &&
    a.bounds.GetNorthWest() == b.bounds.GetNorthWest() &&
    a.bounds.GetSouthEast() == b.bounds.GetSouthEast();
}

void
TrailRenderer::RefilterTraceFromHistory(const TrailSpatialFilter &filter) noexcept
{
  FilterTraceByBounds(history, trace, filter);

  merge_vario_samples.clear();
  if (trace.empty())
    return;

  const auto vario_min = trace.front().GetTime();
  merge_vario_samples.reserve(history_vario.size());
  for (const auto &s : history_vario) {
    if (s.time >= vario_min)
      merge_vario_samples.push_back(s);
  }
}

/**
 * A high and a low percentile rather than the extremes, so a gust
 * spike does not take the strongest colours away from the lift the
 * trail mostly shows; in steps of 0.25 m/s, so the scale (and the
 * cached trail) changes only now and then.
 */
static std::pair<double, double>
ComputeVarioRange(const TracePointVector &trace)
{
  static constexpr double PERCENTILE = 0.05, STEP = 0.25;
  double value_max = 0.75;
  double value_min = -2.0;
  if (!trace.empty()) {
    const auto [low, high] = trace.GetVarioPercentiles(PERCENTILE);
    value_max = std::max(std::ceil(high / STEP) * STEP, value_max);
    value_min = std::min(std::floor(low / STEP) * STEP, value_min);
  }

  value_max = std::min(7.5, value_max);
  value_min = std::max(-5.0, value_min);
  return std::make_pair(value_min, value_max);
}

bool
TrailRenderer::SyncTrace(const TraceComputer &trace_computer,
                         const TrailQuery &query) noexcept
{
  Serial append{}, modify{};
  try {
    trace_computer.LockedGetSerials(append, modify);
  } catch (const std::bad_alloc &) {
    InvalidateHistory();
    InvalidateSegmentCache();
    trace.clear();
    merge_vario_samples.clear();
    return false;
  }

  const bool have_history = history_valid;
  const bool modify_ok =
    have_history && modify == history_modify_serial;
  const bool min_time_ok =
    have_history && history_min_time == query.min_time;
  const bool append_ok =
    have_history && append == history_append_serial;
  const bool view_ok =
    have_history && TrailQueryViewEqual(last_query, query);

  if (modify_ok && min_time_ok && append_ok && view_ok) {
    synced_append_serial = append;
    synced_modify_serial = modify;
    return !trace.empty();
  }

  try {
    if (!modify_ok || !min_time_ok) {
      trace_computer.LockedCopyHistory(query.min_time, history,
                                       history_vario, &append, &modify);
      history_append_serial = append;
      history_modify_serial = modify;
      history_min_time = query.min_time;
      history_valid = true;
    } else if (!append_ok) {
      const TracePoint::Time after =
        history.empty() ? TracePoint::Time{} : history.back().GetTime();
      trace_computer.LockedAppendHistoryAfter(after, history, history_vario,
                                              &append, &modify);
      history_append_serial = append;
      history_modify_serial = modify;
    }

    const TrailSpatialFilter filter =
      trace_computer.LockedMakeSpatialFilter(query);
    RefilterTraceFromHistory(filter);
    vario_range = ComputeVarioRange(trace);
  } catch (const std::bad_alloc &) {
    InvalidateHistory();
    InvalidateSegmentCache();
    trace.clear();
    merge_vario_samples.clear();
    return false;
  }

  last_query = query;
  last_query.min_time = query.min_time;
  synced_append_serial = append;
  synced_modify_serial = modify;
  return !trace.empty();
}

unsigned
TrailRenderer::ColorScale::Index(double value) const noexcept
{
  static constexpr unsigned max_index = TrailLook::NUMSNAILCOLORS - 1;

  if (is_altitude) {
    const int idx = int((value - alt_min) * alt_inv_range);
    if (idx <= 0)
      return 0;
    if (unsigned(idx) >= max_index)
      return max_index;
    return unsigned(idx);
  }

  const double cv = value < 0 ? value * neg_inv_min : value * inv_max;
  const int idx =
    int((cv + 1) * (TrailLook::NUMSNAILCOLORS * 0.5));
  if (idx <= 0)
    return 0;
  if (unsigned(idx) >= max_index)
    return max_index;
  return unsigned(idx);
}

TrailRenderer::ColorScale
TrailRenderer::ColorScale::FromMinMax(TrailSettings::Type type,
                                      double value_min,
                                      double value_max) noexcept
{
  ColorScale scale;
  if (type == TrailSettings::Type::ALTITUDE) {
    scale.is_altitude = true;
    scale.alt_min = value_min;
    const double range = value_max - value_min;
    scale.alt_inv_range = range > 0
      ? double(TrailLook::NUMSNAILCOLORS - 1) / range
      : 0.;
  } else {
    scale.neg_inv_min = -1.0 / value_min;
    scale.inv_max = 1.0 / value_max;
  }
  return scale;
}

[[gnu::pure]]
static std::pair<double, double>
GetAltitudeRange(const TracePointVector &trace) noexcept
{
  double value_max = 1000;
  double value_min = 500;

  for (const auto &i : trace) {
    value_max = std::max(i.GetAltitude(), value_max);
    value_min = std::min(i.GetAltitude(), value_min);
  }

  return std::make_pair(value_min, value_max);
}

PixelPoint
TrailRenderer::ProjectCachedPathPoint(
    const CachedPathPoint &p,
    const WindowProjection &projection,
    const bool enable_traildrift,
    const GeoPoint &traildrift,
    const TimeStamp drift_now) noexcept
{
  return projection.GeoToScreen(
    enable_traildrift
      ? p.geo.Parametric(traildrift, p.drift.At(drift_now))
      : p.geo);
}

void
TrailRenderer::ProjectCachedColourRun(
    const CachedColourRun &run,
    const size_t start_index,
    const WindowProjection &projection,
    const bool enable_traildrift,
    const GeoPoint &traildrift,
    const TimeStamp drift_now,
    BulkPixelPoint *buffer,
    unsigned &n,
    const bool simplify_projected) noexcept
{
  for (size_t i = start_index; i < run.points.size(); ++i)
    AppendFilteredTrailPoint(
      buffer, n,
      ProjectCachedPathPoint(run.points[i], projection,
                             enable_traildrift, traildrift, drift_now),
      simplify_projected);
}

/** the trail older than this fades by a level */
static constexpr std::chrono::seconds FADE_STEP{60};
static constexpr unsigned FADE_LEVELS = 4;
/** the opacity of the oldest trail, so it still shows its lift */
static constexpr double FADE_MIN = 0.3;

/** how far a fade level goes from the colour to nothing */
static constexpr double
FadeShare(unsigned level) noexcept
{
  return (1 - FADE_MIN) * level / (FADE_LEVELS - 1);
}

/**
 * In a thermal the older trail fades: the level of a point of this
 * time, 0 for the recent ones.
 */
[[gnu::const]]
static unsigned
FadeLevel(const TracePoint::Time time, const TracePoint::Time now) noexcept
{
  if (now <= time)
    return 0;

  return std::min<unsigned>((now - time) / FADE_STEP, FADE_LEVELS - 1);
}

/**
 * Without OpenGL the faded trail is mixed with white instead of drawn
 * translucent.
 */
[[gnu::const]]
static Color
Faded(const Color color, const unsigned level) noexcept
{
  const double f = FadeShare(level);
  auto Mix = [f](uint8_t c) {
    return uint8_t(c + (255 - c) * f);
  };
#ifdef GREYSCALE
  return Color(Mix(color.GetLuminosity()));
#else
  return Color(Mix(color.Red()), Mix(color.Green()), Mix(color.Blue()));
#endif
}

/**
 * The colour of a faded trail dot: translucent with OpenGL, else mixed
 * with white.
 */
[[gnu::const]]
static Color
FadedDot(const Color color, const unsigned level) noexcept
{
#ifdef ENABLE_OPENGL
  return color.WithAlpha(uint8_t(255 * (1 - FadeShare(level))));
#else
  return Faded(color, level);
#endif
}

void
TrailRenderer::DrawCachedSegments(Canvas &canvas,
                                  const WindowProjection &projection,
                                  const TrailSettings::Type type,
                                  const bool scaled_trail,
                                  const bool enable_traildrift,
                                  const GeoPoint &traildrift,
                                  const TimeStamp drift_now,
                                  const std::vector<CachedTrailSegment> &segments,
                                  const bool fade,
                                  const TracePoint::Time now) noexcept
{
  auto LevelOf = [fade, now](const CachedColourRun &run) {
    return fade ? FadeLevel(run.time, now) : 0u;
  };

  const bool suppress_sink_lines = IsVarioDotsOnlyMode(type);
  const bool use_ribbon = UseRibbonTrail(type, scaled_trail);
  const bool simplify_projected = IsLowDpiTrail() && use_ribbon;
  static constexpr unsigned null_color_index =
    TrailLook::NUMSNAILCOLORS / 2;

#ifdef ENABLE_OPENGL
  /* the faded trail translucent, the most recent first and on top;
     where it crosses or joins itself it is blended only once, also
     between colours and fade levels, so neither the joints of a wide
     trail nor the crossings of its circles show */
  static constexpr bool translucent = true;
  static constexpr unsigned N = TrailLook::NUMSNAILCOLORS;
  if (fade) {
    faded_lines.resize((FADE_LEVELS - 1) * N);
    for (const auto &seg : segments) {
      for (const auto &run : seg.colour_runs) {
        const unsigned level = LevelOf(run);
        if (level == 0 || run.points.size() < 2 ||
            (suppress_sink_lines && run.color_index < null_color_index))
          continue;

        auto *dst = Prepare(run.points.size());
        unsigned n = 0;
        ProjectCachedColourRun(run, 0, projection, enable_traildrift,
                               traildrift, drift_now, dst, n,
                               simplify_projected);
        const unsigned i = run.color_index;
        const double radius = use_ribbon
          ? GetRibbonHalfWidth(look, i)
          : GetTrailPen(i, scaled_trail).GetWidth() * 0.5;
        faded_lines[(level - 1) * N + i].AddLine({dst, n}, float(radius));
      }
    }

    RoundLines::BeginGroup();
    for (unsigned level = 1; level < FADE_LEVELS; ++level) {
      const auto alpha = uint8_t(255 * (1 - FadeShare(level)));
      for (unsigned i = 0; i < N; ++i) {
        RoundLines &lines = faded_lines[(level - 1) * N + i];
        lines.Draw(look.trail_pens[i].GetColor().WithAlpha(alpha),
                   false, true);
        lines.clear();
      }
    }
  }
#else
  static constexpr bool translucent = false;
#endif
  auto Translucent = [&](const CachedColourRun &run) {
    return translucent && LevelOf(run) > 0;
  };

  if (use_ribbon) {
    for (const auto &seg : segments) {
      for (const auto &run : seg.colour_runs) {
        if (run.points.size() < 2)
          continue;

        if ((suppress_sink_lines && run.color_index < null_color_index) ||
            Translucent(run))
          continue;

        auto *dst = Prepare(run.points.size());
        unsigned n = 0;
        ProjectCachedColourRun(run, 0, projection, enable_traildrift,
                               traildrift, drift_now, dst, n,
                               simplify_projected);

        DrawRibbonPolyline(canvas, run.color_index, dst, n, LevelOf(run));
      }
    }

    return;
  }

  size_t max_batch_points = 0;
  size_t current_batch_points = 0;
  unsigned current_batch_color = TrailLook::NUMSNAILCOLORS;
  for (const auto &seg : segments) {
    for (const auto &run : seg.colour_runs) {
      if (run.points.size() < 2)
        continue;

      if (suppress_sink_lines && run.color_index < null_color_index)
        continue;

      if (run.color_index != current_batch_color) {
        max_batch_points = std::max(max_batch_points, current_batch_points);
        current_batch_points = 0;
        current_batch_color = run.color_index;
      }

      current_batch_points += run.points.size();
    }
  }

  max_batch_points = std::max(max_batch_points, current_batch_points);
  if (max_batch_points > 0)
    points.GrowDiscard(max_batch_points);

  unsigned batch_color = TrailLook::NUMSNAILCOLORS;
  unsigned batch_fade = 0;
  unsigned batch_n = 0;

  auto flush_batch = [&]() noexcept {
    if (batch_n < 2)
      return;

    const Pen &pen = GetTrailPen(batch_color, scaled_trail);
    if (batch_fade > 0)
      canvas.Select(Pen(pen.GetWidth(), Faded(pen.GetColor(), batch_fade)));
    else
      canvas.Select(pen);
    DrawPreparedPolyline(canvas, batch_n);
    batch_n = 0;
  };

  for (const auto &seg : segments) {
    for (const auto &run : seg.colour_runs) {
      if (run.points.size() < 2)
        continue;

      if ((suppress_sink_lines && run.color_index < null_color_index) ||
          Translucent(run)) {
        flush_batch();
        continue;
      }

      const unsigned level = LevelOf(run);
      if (run.color_index != batch_color || level != batch_fade)
        flush_batch();

      batch_color = run.color_index;
      batch_fade = level;

      size_t start = 0;
      if (batch_n > 0 && !run.points.empty()) {
        const PixelPoint junction =
          ProjectCachedPathPoint(run.points.front(), projection,
                                 enable_traildrift, traildrift, drift_now);
        if (junction.x == points[batch_n - 1].x &&
            junction.y == points[batch_n - 1].y)
          start = 1;
      }

      ProjectCachedColourRun(run, start, projection,
                             enable_traildrift, traildrift, drift_now,
                             points.data(), batch_n, simplify_projected);
    }
  }

  flush_batch();
}

void
TrailRenderer::AppendColourRun(std::vector<CachedColourRun> &runs,
                               const unsigned color_index,
                               const CachedPathPoint &pt) noexcept
{
  if (!runs.empty() && runs.back().color_index == color_index) {
    runs.back().points.push_back(pt);
    return;
  }

  std::vector<CachedPathPoint> pts;
  if (!runs.empty())
    pts.push_back(runs.back().points.back());
  pts.push_back(pt);
  runs.push_back({color_index, std::move(pts)});
}

TrailRenderer::CachedPathPoint
TrailRenderer::LerpCachedPathPoint(const GeoPoint &g0, const GeoPoint &g1,
                                   const DriftTerms &d0,
                                   const DriftTerms &d1,
                                   const double u) noexcept
{
  return {g0.Interpolate(g1, u), d0 * (1. - u) + d1 * u};
}

void
TrailRenderer::BuildDirectColourRuns(
    const double prev_value, const double curr_value,
    const GeoPoint &prev_geo,
    const GeoPoint &curr_geo,
    const DriftTerms &prev_drift,
    const DriftTerms &curr_drift,
    const std::vector<PixelPoint> &segment_pts,
    TrailSettings::Type type,
    const ColorScale &color_scale,
    bool use_merge_vario,
    std::vector<CachedColourRun> &runs) noexcept
{
  if (segment_pts.size() < 2)
    return;

  const double piece_count =
    segment_pts.size() > 1
      ? static_cast<double>(segment_pts.size() - 1)
      : 1.0;

  for (size_t j = 0; j + 1 < segment_pts.size(); ++j) {
    const double u = static_cast<double>(j) / piece_count;
    const double interp_value =
      InterpolatePieceValue(type, prev_value, curr_value,
                            unsigned(j), piece_count, use_merge_vario,
                            vario_breakpoints);

    AppendColourRun(runs, color_scale.Index(interp_value),
                    LerpCachedPathPoint(prev_geo, curr_geo,
                                        prev_drift, curr_drift, u));
  }

  AppendColourRun(runs, color_scale.Index(curr_value),
                  {curr_geo, curr_drift});
}

void
TrailRenderer::BuildSmoothColourRuns(
    const GeoPoint &g0, const GeoPoint &g1,
    const GeoPoint &g2, const GeoPoint &g3,
    const DriftTerms &d0, const DriftTerms &d1,
    const DriftTerms &d2, const DriftTerms &d3,
    const unsigned num_segments,
    const double prev_value, const double curr_value,
    TrailSettings::Type type,
    const ColorScale &color_scale,
    bool use_merge_vario,
    std::vector<CachedColourRun> &runs) noexcept
{
  const double piece_count = static_cast<double>(num_segments);

  AppendColourRun(runs, color_scale.Index(prev_value), {g1, d1});

  for (unsigned j = 0; j < num_segments; ++j) {
    const unsigned next_piece = j + 1;
    const double t = static_cast<double>(next_piece) / piece_count;

    CachedPathPoint next{g2, d2};
    if (next_piece != num_segments) {
      /* same weights as the position, so the drifted curve is the
         spline through the drifted fixes */
      const CatmullRomWeights c = ComputeCatmullRomWeights(t);
      next = {CatmullRomGeo(g0, g1, g2, g3, t),
              d0 * c.c0 + d1 * c.c1 + d2 * c.c2 + d3 * c.c3};
    }

    const double interp_value =
      InterpolatePieceValue(type, prev_value, curr_value,
                            j, piece_count, use_merge_vario,
                            vario_breakpoints);

    AppendColourRun(runs, color_scale.Index(interp_value), next);
  }
}

void
TrailRenderer::BuildCachedSegment(const WindowProjection &projection,
                                  const size_t leg_index,
                                  TrailSettings::Type type,
                                  const ColorScale &color_scale,
                                  const bool use_smoothing,
                                  const unsigned num_segments,
                                  const size_t first_smoothed_point,
                                  size_t &merge_sample_index,
                                  CachedTrailSegment &dest) noexcept
{
  assert(leg_index + 1 < trace.size());

  const TracePoint &prev_tp = trace[leg_index];
  const TracePoint &curr_tp = trace[leg_index + 1];
  const GeoPoint gp0 = prev_tp.GetLocation();
  const GeoPoint gp1 = curr_tp.GetLocation();
  dest.colour_runs.clear();

  const double prev_value =
    type == TrailSettings::Type::ALTITUDE
      ? prev_tp.GetAltitude() : prev_tp.GetVario();
  const double curr_value =
    type == TrailSettings::Type::ALTITUDE
      ? curr_tp.GetAltitude() : curr_tp.GetVario();

  const bool use_merge_vario =
    type != TrailSettings::Type::ALTITUDE &&
    !merge_vario_samples.empty();

  if (use_merge_vario)
    BuildVarioBreakpoints(prev_tp.GetTime(), prev_value,
                          curr_tp.GetTime(), curr_value,
                          merge_vario_samples, merge_sample_index,
                          vario_breakpoints);
  else
    vario_breakpoints.clear();

  /* the spline's outer control points, clamped at the trace ends */
  const TracePoint &before_tp = leg_index >= 1
    ? trace[leg_index - 1]
    : prev_tp;
  const TracePoint &after_tp = leg_index + 2 < trace.size()
    ? trace[leg_index + 2]
    : curr_tp;

  const GeoPoint g0 = before_tp.GetLocation();
  const GeoPoint g1 = gp0;
  const GeoPoint g2 = gp1;
  const GeoPoint g3 = after_tp.GetLocation();

  const auto prev_drift = DriftTerms::FromTracePoint(prev_tp);
  const auto curr_drift = DriftTerms::FromTracePoint(curr_tp);

  if (use_smoothing && leg_index + 1 > first_smoothed_point) {
    BuildSmoothColourRuns(g0, g1, g2, g3,
                          DriftTerms::FromTracePoint(before_tp), prev_drift,
                          curr_drift, DriftTerms::FromTracePoint(after_tp),
                          num_segments, prev_value, curr_value,
                          type, color_scale,
                          use_merge_vario, dest.colour_runs);
  } else {
    const PixelPoint p1s = projection.GeoToScreen(gp0);
    const PixelPoint p2s = projection.GeoToScreen(gp1);
    BuildDirectSegmentPoints(p1s, p2s, vario_breakpoints,
                             use_merge_vario, interpolated);
    BuildDirectColourRuns(prev_value, curr_value, gp0, gp1,
                          prev_drift, curr_drift,
                          interpolated, type, color_scale, use_merge_vario,
                          dest.colour_runs);
  }

  MergeAdjacentColourRuns(dest.colour_runs);

  for (auto &run : dest.colour_runs)
    run.time = curr_tp.GetTime();
}

void
TrailRenderer::UpdateSegmentCache(const WindowProjection &projection,
                                  TrailSettings::Type type,
                                  const ColorScale &color_scale,
                                  const bool use_smoothing,
                                  const unsigned num_segments,
                                  const size_t first_smoothed_point,
                                  const size_t from_leg,
                                  const bool rebuild) noexcept
{
  if (rebuild) {
    segment_cache.clear();
    merge_sample_search_index = 0;
  }

  if (trace.size() < 2)
    return;

  const size_t start_leg = rebuild ? 0 : from_leg;
  if (rebuild)
    segment_cache.reserve(trace.size() - 1);
  else if (from_leg < segment_cache.size()) {
    segment_cache.resize(from_leg);
    merge_sample_search_index =
      from_leg < trace.size()
        ? FindMergeSampleIndexAtOrAfter(trace[from_leg].GetTime(),
                                        merge_vario_samples)
        : merge_vario_samples.size();
  }

  for (size_t leg = start_leg; leg + 1 < trace.size(); ++leg) {
    segment_cache.emplace_back();
    BuildCachedSegment(projection, leg, type, color_scale,
                       use_smoothing, num_segments, first_smoothed_point,
                       merge_sample_search_index, segment_cache.back());
  }
}

void
TrailRenderer::DrawOpenLeg(Canvas &canvas,
                           const TrailSettings &settings,
                           const ColorScale &color_scale,
                           const bool scaled_trail,
                           const NMEAInfo &basic,
                           const PixelPoint aircraft_pos) noexcept
{
  if (valid_points.size() < 1)
    return;

  const TrailPointData &last_data = valid_points.back();

  const bool draw_lines =
    !(last_data.value < 0 && IsVarioDotsOnlyMode(settings.type));

  if (!draw_lines)
    return;

  const bool use_merge_vario =
    settings.type != TrailSettings::Type::ALTITUDE &&
    !merge_vario_samples.empty();

  TrailPointData open_end{aircraft_pos, last_data.value,
                          basic.time.Cast<TracePoint::Time>()};

  if (use_merge_vario)
    BuildVarioBreakpoints(last_data.time, last_data.value,
                          basic.time.Cast<TracePoint::Time>(),
                          last_data.value,
                          merge_vario_samples, merge_sample_search_index,
                          vario_breakpoints);
  else
    vario_breakpoints.clear();

  /* a straight line from the newest fix to the aircraft: this span
     is shorter than one fix interval, and a spline through it
     overshoots while the aircraft is still close to that fix */
  BuildDirectSegmentPoints(last_data.point, aircraft_pos,
                           vario_breakpoints, use_merge_vario,
                           interpolated);
  DrawVarioColouredPolyline(canvas, interpolated, settings.type,
                            last_data, open_end, color_scale,
                            scaled_trail, use_merge_vario,
                            unsigned(interpolated.size() - 1));
}

void
TrailRenderer::Draw(Canvas &canvas, const TraceComputer &trace_computer,
                    const WindowProjection &projection,
                    TimeStamp min_time,
                    bool enable_traildrift, const bool enable_fade,
                    const PixelPoint pos,
                    const NMEAInfo &basic, const DerivedInfo &calculated,
                    const TrailSettings &settings) noexcept
{
  if (settings.length == TrailSettings::Length::OFF)
    return;

  const TrailQuery query = MakeTrailQuery(min_time, projection);
  if (!SyncTrace(trace_computer, query))
    return;

  if (!basic.location_available || !calculated.wind_available)
    enable_traildrift = false;

  GeoPoint traildrift;
  if (enable_traildrift) {
    GeoPoint tp1 = FindLatitudeLongitude(basic.location,
                                         calculated.wind.bearing,
                                         calculated.wind.norm);
    traildrift = basic.location - tp1;
  }

  const auto minmax = settings.type == TrailSettings::Type::ALTITUDE
    ? GetAltitudeRange(trace)
    : vario_range;
  const ColorScale color_scale =
    ColorScale::FromMinMax(settings.type, minmax.first, minmax.second);

  const double map_scale = projection.GetMapScale();
  const bool zoomed_in = map_scale <= TRAIL_ZOOMED_OUT_MAP_SCALE;
  const bool scaled_trail = settings.scaling_enabled && zoomed_in;

  const bool use_smoothing = UseTrailSmoothing(settings.type, map_scale);

  const bool append_changed =
    synced_append_serial != cache_append_serial;
  const bool modify_changed =
    synced_modify_serial != cache_modify_serial;
  const size_t leg_count = trace.size() >= 2 ? trace.size() - 1 : 0;

  if (!stable_drift_time.IsDefined() || append_changed || modify_changed ||
      leg_count > segment_cache.size())
    stable_drift_time = basic.time;

  valid_points.clear();
  valid_points.reserve(trace.size());

  for (const auto &i : trace) {
    /* the same drift as the cached segments, so both meet at the
       fixes */
    const PixelPoint pt =
      ProjectCachedPathPoint({i.GetLocation(),
                              DriftTerms::FromTracePoint(i)},
                             projection, enable_traildrift, traildrift,
                             stable_drift_time);
    const double value = (settings.type == TrailSettings::Type::ALTITUDE)
      ? i.GetAltitude() : i.GetVario();
    valid_points.push_back({pt, value, i.GetTime()});
  }

  if (valid_points.empty())
    return;

  const size_t first_smoothed_point =
    use_smoothing ? GetFirstSmoothedPointIndex(valid_points.size())
                  : valid_points.size();
  const unsigned num_segments = use_smoothing ? TRAIL_SMOOTH_SEGMENTS : 0u;

  const TrailDrawFingerprint new_fingerprint{
    projection.GetScale(),
    query.bounds,
    minmax.first,
    minmax.second,
    settings.type,
  };

  const bool fingerprint_changed = !(fingerprint == new_fingerprint);

  if (modify_changed || fingerprint_changed)
    UpdateSegmentCache(projection, settings.type, color_scale,
                       use_smoothing, num_segments, first_smoothed_point,
                       0, true);
  else if (leg_count > segment_cache.size()) {
    const size_t rebuild_from =
      use_smoothing && leg_count > MAX_SMOOTHED_TRAIL_POINTS
        ? leg_count - MAX_SMOOTHED_TRAIL_POINTS
        : use_smoothing ? 0 : segment_cache.size();
    UpdateSegmentCache(projection, settings.type, color_scale,
                       use_smoothing, num_segments, first_smoothed_point,
                       rebuild_from, false);
  }
  else if (leg_count < segment_cache.size())
    segment_cache.resize(leg_count);

  cache_append_serial = synced_append_serial;
  cache_modify_serial = synced_modify_serial;
  fingerprint = new_fingerprint;

  const auto now = basic.time.Cast<TracePoint::Time>();
  {
    /* the faded dots blend with the map */
#ifdef ENABLE_OPENGL
    const ScopeAlphaBlend alpha_blend;
#endif

    for (size_t i = 1; i < valid_points.size(); ++i) {
      const auto &curr_data = valid_points[i];
      const unsigned color_index = color_scale.Index(curr_data.value);

      const bool draw_dots =
        (curr_data.value < 0 &&
         (IsVarioDotsOnlyMode(settings.type) ||
          settings.type == TrailSettings::Type::VARIO_DOTS_AND_LINES ||
          settings.type == TrailSettings::Type::VARIO_EINK)) ||
        (curr_data.value >= 0 &&
         (settings.type == TrailSettings::Type::VARIO_DOTS_AND_LINES ||
          settings.type == TrailSettings::Type::VARIO_EINK));

      if (!draw_dots)
        continue;

      const auto &prev_data = valid_points[i - 1];
      const unsigned level = enable_fade ? FadeLevel(curr_data.time, now) : 0;
      const Pen &pen = look.trail_pens[color_index];
      if (level > 0)
        canvas.Select(Brush(FadedDot(pen.GetColor(), level)));
      else
        canvas.Select(look.trail_brushes[color_index]);
      if (curr_data.value < 0)
        canvas.SelectNullPen();
      else if (level > 0)
        canvas.Select(Pen(pen.GetWidth(), FadedDot(pen.GetColor(), level)));
      else
        canvas.Select(pen);
      canvas.DrawCircle({(curr_data.point.x + prev_data.point.x) / 2,
                         (curr_data.point.y + prev_data.point.y) / 2},
                        look.trail_widths[color_index]);
    }
  }

  DrawCachedSegments(canvas, projection, settings.type, scaled_trail,
                     enable_traildrift, traildrift, stable_drift_time,
                     segment_cache, enable_fade, now);
  DrawOpenLeg(canvas, settings, color_scale, scaled_trail, basic, pos);
}

void
TrailRenderer::Draw(Canvas &canvas, const WindowProjection &projection) noexcept
{
  canvas.Select(look.trace_pen);
  DrawTraceVector(canvas, projection, trace);
}

void
TrailRenderer::Draw(Canvas &canvas, const TraceComputer &trace_computer,
                    const WindowProjection &projection,
                    TimeStamp min_time) noexcept
{
  if (LoadTrace(trace_computer, min_time, projection))
    Draw(canvas, projection);
}

BulkPixelPoint *
TrailRenderer::Prepare(unsigned n) noexcept
{
  points.GrowDiscard(n);
  return points.data();
}

const Pen &
TrailRenderer::GetTrailPen(unsigned color_index,
                           bool scaled_trail) const noexcept
{
  return scaled_trail
    ? look.scaled_trail_pens[color_index]
    : look.trail_pens[color_index];
}

void
TrailRenderer::SelectTrailPen(Canvas &canvas, unsigned color_index,
                              bool scaled_trail) const noexcept
{
  canvas.Select(GetTrailPen(color_index, scaled_trail));
}

void
TrailRenderer::DrawColourPolyline(Canvas &canvas, unsigned color_index,
                                  TrailSettings::Type type,
                                  bool scaled_trail,
                                  const std::vector<PixelPoint> &pts,
                                  size_t first, size_t last) noexcept
{
  assert(first <= last);
  assert(last < pts.size());

  const unsigned n = unsigned(last - first + 1);
  if (n < 2)
    return;

  const bool simplify_projected = IsLowDpiTrail() &&
    (UseRibbonTrail(type, scaled_trail) || !scaled_trail);
  auto *dst = Prepare(n);
  unsigned filtered_n = 0;
  for (size_t i = first; i <= last; ++i)
    AppendFilteredTrailPoint(dst, filtered_n, pts[i], simplify_projected);

  if (filtered_n < 2)
    return;

  if (UseRibbonTrail(type, scaled_trail)) {
    DrawRibbonPolyline(canvas, color_index, dst, filtered_n);
    return;
  }

  SelectTrailPen(canvas, color_index, scaled_trail);
  DrawPreparedPolyline(canvas, filtered_n);
}

void
TrailRenderer::DrawRibbonPolyline(Canvas &canvas, unsigned color_index,
                                  const BulkPixelPoint *pts,
                                  unsigned n, unsigned fade) noexcept
{
  if (n < 2)
    return;

  const double half_width = GetRibbonHalfWidth(look, color_index);

#ifdef ENABLE_OPENGL
  /* One triangle strip per colour run (#3128).  Caps replace the
     per-vertex DrawCircle join discs on the OpenGL path.  OpenGL
     faded ribbon runs are drawn via RoundLines above; fade is kept
     for the memory-canvas path and for callers that pass it. */
  const unsigned line_width =
    unsigned(std::max(1., std::ceil(half_width * 2.)));

  /* Shared scratch buffer: Draw() runs on the single render
     thread, so DrawRibbonPolyline is not reentrant. */
  static AllocatedArray<BulkPixelPoint> strip_buffer;
  const unsigned strip_len =
    LineToTriangles(pts, n, strip_buffer, line_width, false, true);
  if (strip_len == 0)
    return;

  canvas.SelectNullPen();
  OpenGL::solid_shader->Use();
  if (fade > 0) {
    const Brush brush(Faded(look.trail_pens[color_index].GetColor(),
                            fade));
    brush.Bind();
  } else
    look.trail_brushes[color_index].Bind();
  const ScopeVertexPointer vp{strip_buffer.data()};
  glDrawArrays(GL_TRIANGLE_STRIP, 0, GLsizei(strip_len));
#else
  const unsigned join_radius = unsigned(std::ceil(half_width));

  canvas.SelectNullPen();
  if (fade > 0)
    canvas.Select(Brush(Faded(look.trail_pens[color_index].GetColor(),
                              fade)));
  else
    canvas.Select(look.trail_brushes[color_index]);

  for (unsigned i = 0; i + 1 < n; ++i) {
    const auto &a = pts[i];
    const auto &b = pts[i + 1];
    const double dx = double(b.x - a.x);
    const double dy = double(b.y - a.y);
    const double length = std::hypot(dx, dy);
    if (length <= 0.)
      continue;

    const double ux = dx / length;
    const double uy = dy / length;
    const double nx = -uy * half_width;
    const double ny = ux * half_width;
    const double overlap = 0.5;
    const double ax = double(a.x) - ux * overlap;
    const double ay = double(a.y) - uy * overlap;
    const double bx = double(b.x) + ux * overlap;
    const double by = double(b.y) + uy * overlap;

    BulkPixelPoint polygon[4] = {
      RoundRibbonPoint(ax + nx, ay + ny),
      RoundRibbonPoint(ax - nx, ay - ny),
      RoundRibbonPoint(bx - nx, by - ny),
      RoundRibbonPoint(bx + nx, by + ny),
    };

    canvas.DrawPolygon(polygon, 4);
  }

  if (join_radius > 1) {
    /* including both ends: the next colour run or leg starts there
       with another heading, and without a round cap a wedge stays
       open on the outside of a tight turn */
    for (unsigned i = 0; i < n; ++i)
      canvas.DrawCircle({pts[i].x, pts[i].y}, join_radius);
  }
#endif
}

void
TrailRenderer::DrawVarioColouredPolyline(Canvas &canvas,
                                         const std::vector<PixelPoint> &pts,
                                         TrailSettings::Type type,
                                         const TrailPointData &prev_data,
                                         const TrailPointData &curr_data,
                                         const ColorScale &color_scale,
                                         const bool scaled_trail,
                                         const bool use_merge_vario,
                                         const unsigned num_pieces) noexcept
{
  if (pts.size() < 2 || num_pieces == 0)
    return;

  const double piece_count = static_cast<double>(num_pieces);

  size_t run_start = 0;
  unsigned run_color = 0;
  bool run_active = false;

  auto flush_colour_run = [&](size_t run_end) {
    if (!run_active || run_end <= run_start)
      return;
    DrawColourPolyline(canvas, run_color, type, scaled_trail,
                       pts, run_start, run_end);
  };

  for (unsigned j = 0; j < num_pieces; ++j) {
    const unsigned seg_color_index =
      color_scale.Index(InterpolatePieceValue(type, prev_data.value,
                                              curr_data.value, j,
                                              piece_count, use_merge_vario,
                                              vario_breakpoints));

    if (!run_active) {
      run_start = j;
      run_color = seg_color_index;
      run_active = true;
    } else if (seg_color_index != run_color) {
      flush_colour_run(j);
      run_start = j;
      run_color = seg_color_index;
    }
  }

  if (run_active)
    flush_colour_run(pts.size() - 1);
}

void
TrailRenderer::DrawPreparedPolyline(Canvas &canvas, unsigned n) noexcept
{
  assert(points.size() >= n);

  canvas.DrawPolyline(points.data(), n);
}

void
TrailRenderer::DrawPreparedPolygon(Canvas &canvas, unsigned n) noexcept
{
  assert(points.size() >= n);

  canvas.DrawPolygon(points.data(), n);
}

void
TrailRenderer::DrawTraceVector(Canvas &canvas, const Projection &projection,
                               const ContestTraceVector &trace) noexcept
{
  const unsigned n = trace.size();

  std::transform(trace.begin(), trace.end(), Prepare(n), [&projection](const auto &i){
    return projection.GeoToScreen(i.GetLocation());
  });

  DrawPreparedPolyline(canvas, n);
}

void
TrailRenderer::DrawTriangle(Canvas &canvas, const Projection &projection,
                            const ContestTraceVector &trace) noexcept
{
  assert(trace.size() == 5);

  const unsigned start = 1, n = 3;

  auto *p = Prepare(n);

  for (unsigned i = start; i < start + n; ++i)
    *p++ = projection.GeoToScreen(trace[i].GetLocation());

  DrawPreparedPolygon(canvas, n);
}

void
TrailRenderer::DrawTraceVector(Canvas &canvas, const Projection &projection,
                               const TracePointVector &trace) noexcept
{
  const unsigned n = trace.size();

  std::transform(trace.begin(), trace.end(), Prepare(n), [&projection](const auto &i){
    return projection.GeoToScreen(i.GetLocation());
  });

  DrawPreparedPolyline(canvas, n);
}
