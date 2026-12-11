// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <optional>
#include <span>

struct GeoPoint;
class OrderedTask;

/**
 * The shapes the DMSt gives a bonus for (DMSt-Wettbewerbsordnung
 * 2025, V2.4, section 4.1.5).
 */
namespace DMStShapeRules {

/**
 * Section 4.1: the points of a declared flight, start and finish and
 * up to twelve turn points, for three laps.
 */
constexpr unsigned MAX_POINTS = 2 + 12;

/**
 * Section 4.1.5.1: is the shortest leg of the triangle #a, #b, #c at
 * least 28% of its perimeter, or from 500 km at least 25% with the
 * longest at most 45%?
 */
[[gnu::pure]]
bool
IsTriangle(const GeoPoint &a, const GeoPoint &b, const GeoPoint &c) noexcept;

/**
 * Section 4.1.5.2: can the quadrilateral be described by two
 * triangles that share a leg, do not lie on top of each other and
 * meet the same rule of 4.1.5.1?  The shared leg is a diagonal with
 * the other two corners on either side of it.
 */
[[gnu::pure]]
bool
IsQuadrilateral(std::span<const GeoPoint, 4> corners) noexcept;

/**
 * Is #task a closed DMSt task whose four points from #first make a
 * DMSt quadrilateral ("Viereck")?  The task must have these four
 * points.
 */
[[gnu::pure]]
bool
IsTaskQuadrilateral(const OrderedTask &task, unsigned first) noexcept;

/**
 * Are start and finish of the task through #points on one point, as
 * AbstractTaskFactory::IsClosed() sees it?
 */
[[gnu::pure]]
bool
StartIsFinish(std::span<const GeoPoint> points) noexcept;

/** The laps of a task that flies its corners more than once. */
struct Laps {
  /** the index of the first corner: 0 if the start is one */
  unsigned first;

  /** the corners of one lap: 3 or 4 */
  unsigned corners;
};

/**
 * Section 4.1.5.5: does the closed task through #points fly the same
 * three or four corners two or three times?
 */
[[gnu::pure]]
std::optional<Laps>
FindLaps(std::span<const GeoPoint> points) noexcept;

/**
 * Section 4.1.5.5: is a lap of #laps through #points a triangle or a
 * quadrilateral, as the bonus for the laps needs?
 */
[[gnu::pure]]
bool
IsLapShape(std::span<const GeoPoint> points, const Laps &laps) noexcept;

} // namespace DMStShapeRules
