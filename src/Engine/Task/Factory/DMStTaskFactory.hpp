// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "TouringTaskFactory.hpp"

/**
 * Factory for tasks declared to the DMSt (DMSt-Wettbewerbsordnung
 * 2025, V2.4, section 4.1): the zones of a touring task, with the
 * 1 km start and finish circles of section 4.1.3.
 */
class DMStTaskFactory final : public TouringTaskFactory {
public:
  DMStTaskFactory(OrderedTask &_task, const TaskBehaviour &tb) noexcept;

  /**
   * The DMSt fixes the start and finish radius: every point gets
   * 1 km, and converting or loading a task recreates every point.
   */
  void GetPointDefaultSizes(TaskPointFactoryType type,
                            double &start_radius,
                            double &turnpoint_radius,
                            double &finish_radius) const noexcept override;

  /**
   * Adds the warnings #NO_DMST_SHAPE_BONUS and
   * #TOO_MANY_DMST_TURNPOINTS.
   */
  TaskValidationErrorSet Validate() const noexcept override;
};
