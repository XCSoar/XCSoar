// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

class OrderedTask;

namespace FAITriangleValidator
{
  bool Validate(const OrderedTask &task);

  /**
   * Is the task closed around three turn points?  Its triangle is the
   * one of the turn points, wherever the start lies (FAI Sporting Code
   * Section 3, 1.4.2h).
   */
  [[gnu::pure]]
  bool HasThreeTurnPoints(const OrderedTask &task) noexcept;
}
