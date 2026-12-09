// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "time/FloatDuration.hxx"

#include <type_traits>

struct ContestResult
{
  /** Score (pts) according to contest rule */
  double score;
  /** Optimum distance (m) travelled according to contest rule */
  double distance;
  /** Time (s) of optimised OLC path */
  FloatDuration time;

  /**
   * Is the path a closed triangle?  Then points 1 to 3 of the
   * solution are its corners, and the first and the last point are
   * where the closed part of the flight begins and ends; #distance is
   * the perimeter 1-2-3-1, except for XContest and DHV-XC, which
   * deduct the closing gap (XContestTriangle::CalculateResult()).
   */
  bool triangle;

  constexpr void Reset() noexcept {
    score = 0;
    distance = 0;
    time = {};
    triangle = false;
  }

  constexpr bool IsDefined() const noexcept {
    return score > 0;
  }

  /**
   * Returns the average speed on the optimised path [m/s].  Returns
   * zero if the result is invalid.
   */
  constexpr double GetSpeed() const noexcept {
    return time.count() > 0
      ? distance / time.count()
      : 0.;
  }
};

static_assert(std::is_trivial<ContestResult>::value, "type is not trivial");
