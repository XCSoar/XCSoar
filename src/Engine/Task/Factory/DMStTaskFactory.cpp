// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DMStTaskFactory.hpp"
#include "Constraints.hpp"
#include "Task/Shapes/DMStShapeRules.hpp"
#include "Task/Ordered/OrderedTask.hpp"
#include "Task/Ordered/Points/OrderedTaskPoint.hpp"
#include "Geo/GeoPoint.hpp"
#include "util/StaticArray.hxx"

#include <span>

using DMStShapeRules::MAX_POINTS;

static constexpr TaskFactoryConstraints dmst_constraints = {
  true,
  /* the finish at most 1000 m below the start (section 4.1); the
     DMSt has no other start or finish limit */
  true,
  true,
  false,
  false,
  /* as a racing task, though the DMSt scores at most twelve turn
     points (section 4.1): converting or loading a task keeps its
     route */
  2, 30,
};

DMStTaskFactory::DMStTaskFactory(OrderedTask &_task,
                                 const TaskBehaviour &tb) noexcept
  :TouringTaskFactory(dmst_constraints, _task, tb)
{
}

/** Section 4.1.3: the circle around the start and the finish [m]. */
static constexpr double CIRCLE_RADIUS = 1000;

void
DMStTaskFactory::GetPointDefaultSizes(
  [[maybe_unused]] const TaskPointFactoryType type,
  double &start_radius, [[maybe_unused]] double &turnpoint_radius,
  double &finish_radius) const noexcept
{
  start_radius = finish_radius = CIRCLE_RADIUS;
}

using DMStShapeRules::StartIsFinish;

/** The four corners from #first. */
static constexpr std::span<const GeoPoint, 4>
Corners(std::span<const GeoPoint> points, unsigned first) noexcept
{
  return points.subspan(first).first<4>();
}

/** Does the task through the points #p get a bonus for its shape? */
[[gnu::pure]]
static bool
HasShapeBonus(std::span<const GeoPoint> p) noexcept
{
  switch (p.size()) {
  case 2:
    /* section 4.1.5.4: goal flight, to another point */
    return p[0] != p[1];

  case 3:
    /* section 4.1.5.3: out-and-return, to another point */
    return StartIsFinish(p) && p[1] != p[0];

  case 4:
    /* section 4.1.5.1: a triangle with the start as a corner */
    return StartIsFinish(p) && DMStShapeRules::IsTriangle(p[0], p[1], p[2]);

  case 5:
    /* section 4.1.5.1: a triangle between the three turn points, or
       section 4.1.5.2: a quadrilateral with the start as a corner */
    return StartIsFinish(p) &&
      (DMStShapeRules::IsTriangle(p[1], p[2], p[3]) ||
       DMStShapeRules::IsQuadrilateral(Corners(p, 0)));

  case 6:
    /* section 4.1.5.2: a quadrilateral of the four turn points */
    return StartIsFinish(p) && DMStShapeRules::IsQuadrilateral(Corners(p, 1));

  default:
    return false;
  }
}

TaskValidationErrorSet
DMStTaskFactory::Validate() const noexcept
{
  auto errors = TouringTaskFactory::Validate();
  if (task.TaskSize() < 2)
    return errors;

  if (task.TaskSize() > MAX_POINTS) {
    errors |= TaskValidationErrorType::TOO_MANY_DMST_TURNPOINTS;
    return errors;
  }

  StaticArray<GeoPoint, MAX_POINTS> points;
  for (unsigned i = 0; i < task.TaskSize(); ++i)
    points.push_back(task.GetPoint(i).GetLocation());

  if (const auto laps = DMStShapeRules::FindLaps(points)) {
    /* section 4.1.5.5: only laps of a triangle or quadrilateral of
       4.1.5.1 or 4.1.5.2 may have more than three turn points */
    if (!DMStShapeRules::IsLapShape(points, *laps))
      errors |= TaskValidationErrorType::TOO_MANY_DMST_TURNPOINTS;

    return errors;
  }

  /* section 4.1: up to three turn points, four only for a
     quadrilateral */
  const bool bonus = HasShapeBonus(points);
  if (points.size() > 6 || (points.size() == 6 && !bonus))
    errors |= TaskValidationErrorType::TOO_MANY_DMST_TURNPOINTS;
  else if (!bonus)
    errors |= TaskValidationErrorType::NO_DMST_SHAPE_BONUS;

  return errors;
}
