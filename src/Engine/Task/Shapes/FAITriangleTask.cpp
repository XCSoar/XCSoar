// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "FAITriangleTask.hpp"
#include "FAITriangleRules.hpp"
#include "../Ordered/OrderedTask.hpp"
#include "../Ordered/Points/OrderedTaskPoint.hpp"
#include "../Factory/AbstractTaskFactory.hpp"

bool
FAITriangleValidator::Validate(const OrderedTask &task)
{
  const FAITriangleSettings &settings =
    task.GetOrderedTaskSettings().fai_triangle;

  if (task.TaskSize() == 4) {
    if (!task.GetFactory().IsUnique())
      return false;

    const double d1 = task.GetTaskPoint(1).GetVectorPlanned().distance;
    const double d2 = task.GetTaskPoint(2).GetVectorPlanned().distance;
    const double d3 = task.GetTaskPoint(3).GetVectorPlanned().distance;

    return FAITriangleRules::TestDistances(d1, d2, d3, settings);
  }

  /* three turn points: the triangle is the one of the turn points,
     wherever the start lies (FAI Sporting Code Section 3, 1.4.2h);
     the start may be one of the turn points, and two turn points on
     one point fail the distances */
  if (HasThreeTurnPoints(task)) {
    const GeoPoint a = task.GetTaskPoint(1).GetLocation();
    const GeoPoint b = task.GetTaskPoint(2).GetLocation();
    const GeoPoint c = task.GetTaskPoint(3).GetLocation();

    return FAITriangleRules::TestDistances(a.Distance(b), b.Distance(c),
                                           c.Distance(a), settings);
  }

  return false;
}

bool
FAITriangleValidator::HasThreeTurnPoints(const OrderedTask &task) noexcept
{
  return task.TaskSize() == 5 && task.GetFactory().IsClosed();
}
