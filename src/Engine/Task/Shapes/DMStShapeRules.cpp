// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DMStShapeRules.hpp"
#include "Task/Ordered/OrderedTask.hpp"
#include "Task/Ordered/Points/OrderedTaskPoint.hpp"
#include "Task/Factory/AbstractTaskFactory.hpp"
#include "Task/Factory/TaskFactoryType.hpp"
#include "Geo/GeoPoint.hpp"
#include "Math/Angle.hpp"

#include <algorithm>
#include <array>
#include <cassert>

namespace {

/** Which rule of section 4.1.5.1 a triangle meets. */
struct TriangleRules {
  /** a: the shortest leg is at least 28% */
  bool small;

  /** b: from 500 km, the shortest leg at least 25% and the longest
      at most 45% */
  bool large;
};

} // namespace

/**
 * @param scoring_distance the scoring distance of the flight [m]:
 * rule b applies from 500 km
 */
static TriangleRules
CheckTriangle(const GeoPoint &a, const GeoPoint &b, const GeoPoint &c,
              double scoring_distance) noexcept
{
  const double legs[] = {a.Distance(b), b.Distance(c), c.Distance(a)};
  const double total = legs[0] + legs[1] + legs[2];
  const auto [shortest, longest] = std::minmax({legs[0], legs[1], legs[2]});

  /* corners on one point make no triangle, though 0 >= 28% of 0 */
  if (total <= 0)
    return {false, false};

  return {
    shortest >= 0.28 * total,
    scoring_distance >= 500000 &&
    shortest >= 0.25 * total && longest <= 0.45 * total,
  };
}

/** Are #p and #q on different sides of the line from #a to #b? */
static bool
IsOnOppositeSides(const GeoPoint &a, const GeoPoint &b,
                  const GeoPoint &p, const GeoPoint &q) noexcept
{
  const Angle line = a.Bearing(b);
  return (a.Bearing(p) - line).AsDelta().Native() *
    (a.Bearing(q) - line).AsDelta().Native() < 0;
}

namespace DMStShapeRules {

bool
IsTriangle(const GeoPoint &a, const GeoPoint &b, const GeoPoint &c) noexcept
{
  const double perimeter = a.Distance(b) + b.Distance(c) + c.Distance(a);
  const TriangleRules rules = CheckTriangle(a, b, c, perimeter);
  return rules.small || rules.large;
}

bool
IsQuadrilateral(std::span<const GeoPoint, 4> corners) noexcept
{
  double perimeter = 0;
  for (unsigned i = 0; i < 4; ++i)
    perimeter += corners[i].Distance(corners[(i + 1) % 4]);

  for (unsigned i = 0; i < 2; ++i) {
    const GeoPoint &a = corners[i], &b = corners[i + 1],
      &c = corners[i + 2], &d = corners[(i + 3) % 4];
    if (!IsOnOppositeSides(a, c, b, d))
      continue;

    const TriangleRules first = CheckTriangle(a, b, c, perimeter);
    const TriangleRules second = CheckTriangle(a, c, d, perimeter);
    if ((first.small && second.small) || (first.large && second.large))
      return true;
  }

  return false;
}

bool
IsTaskQuadrilateral(const OrderedTask &task, unsigned first) noexcept
{
  assert(first + 4 <= task.TaskSize());

  if (task.GetFactoryType() != TaskFactoryType::DMST ||
      !task.GetFactory().IsClosed())
    return false;

  return IsQuadrilateral(std::array{
    task.GetPoint(first).GetLocation(),
    task.GetPoint(first + 1).GetLocation(),
    task.GetPoint(first + 2).GetLocation(),
    task.GetPoint(first + 3).GetLocation(),
  });
}

bool
StartIsFinish(std::span<const GeoPoint> points) noexcept
{
  return points.size() >= 3 && points.front() == points.back();
}

std::optional<Laps>
FindLaps(std::span<const GeoPoint> points) noexcept
{
  if (!StartIsFinish(points))
    return std::nullopt;

  /* the start lies outside the laps, or it is a corner */
  for (const unsigned first : {1U, 0U}) {
    /* the points up to the finish */
    const unsigned count = points.size() - 1 - first;

    for (const unsigned corners : {3U, 4U}) {
      if (count != 2 * corners && count != 3 * corners)
        continue;

      bool repeats = true;
      for (unsigned i = first + corners; i < first + count; ++i)
        if (points[i] != points[i - corners])
          repeats = false;

      if (repeats)
        return Laps{first, corners};
    }
  }

  return std::nullopt;
}

bool
IsLapShape(std::span<const GeoPoint> points, const Laps &laps) noexcept
{
  const auto lap = points.subspan(laps.first);
  return laps.corners == 4
    ? IsQuadrilateral(lap.first<4>())
    : IsTriangle(lap[0], lap[1], lap[2]);
}

} // namespace DMStShapeRules
