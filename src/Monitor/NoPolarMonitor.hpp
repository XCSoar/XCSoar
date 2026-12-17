// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "time/PeriodClock.hpp"

/**
 * Warns once, 30 seconds after the start, when there is still no glide
 * polar and no plane provides one: final glide and speed to fly are
 * off then.  A vario that sends its polar on connecting has had time
 * by then; a plane with a broken polar was reported at startup.
 */
class NoPolarMonitor {
  PeriodClock since_start;
  bool done = false;

public:
  /**
   * Call regularly from the UI thread once the map is up.
   */
  void Check() noexcept;
};
