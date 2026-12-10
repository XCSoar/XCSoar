// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DMStTaskFactory.hpp"
#include "Constraints.hpp"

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
