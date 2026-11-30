// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "LineSimplify.hpp"
#include "Math/Line2D.hpp"

#include <utility>

/**
 * Squared distance from #p to the segment #a–#b.
 */
[[gnu::pure]]
static ShapeScalar
PointSegmentDistance2(ShapePoint p, ShapePoint a, ShapePoint b) noexcept
{
  const Line2D<ShapePoint> line(a, b);
  if (line.GetSquaredDistance() == 0)
    return (p - a).MagnitudeSquared();

  double t = line.ProjectedRatio(p);
  if (t < 0)
    t = 0;
  else if (t > 1)
    t = 1;
  return (p - line.Interpolate(t)).MagnitudeSquared();
}

void
SimplifyRingRDP(const ShapePoint *src, unsigned n, ShapeScalar eps2,
                std::vector<char> &keep) noexcept
{
  keep.assign(n, 0);
  if (n < 2)
    return;

  keep.front() = 1;
  keep.back() = 1;

  std::vector<std::pair<unsigned, unsigned>> stack;
  stack.emplace_back(0, n - 1);

  while (!stack.empty()) {
    const auto [first, last] = stack.back();
    stack.pop_back();

    unsigned best = 0;
    ShapeScalar best_d2 = eps2;
    for (unsigned i = first + 1; i < last; ++i) {
      const ShapeScalar d2 =
        PointSegmentDistance2(src[i], src[first], src[last]);
      if (d2 > best_d2) {
        best_d2 = d2;
        best = i;
      }
    }

    if (best != 0) {
      keep[best] = 1;
      stack.emplace_back(first, best);
      stack.emplace_back(best, last);
    }
  }
}

void
AppendSimplifiedLine(const ShapePoint *src, unsigned n, ShapeScalar eps,
                     std::vector<ShapePoint> &points,
                     std::vector<unsigned> &counts) noexcept
{
  if (n < 2 || eps < 0)
    return;

  std::vector<char> keep;
  SimplifyRingRDP(src, n, eps * eps, keep);

  unsigned kept = 0;
  for (unsigned i = 0; i < n; ++i)
    kept += keep[i] != 0;
  if (kept < 2)
    return;

  /* Endpoints of a straight run.  Shorter than the band spacing
     means the stick would not show as its own line. */
  if (kept == 2) {
    const auto d = src[n - 1] - src[0];
    if (d.MagnitudeSquared() < eps * eps)
      return;
  }

  counts.push_back(kept);
  points.reserve(points.size() + kept);
  for (unsigned i = 0; i < n; ++i)
    if (keep[i] != 0)
      points.push_back(src[i]);
}
