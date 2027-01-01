// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Engine/Task/Stats/TaskStats.hpp"
#include "TestUtil.hpp"

int main()
{
  plan_tests(3);

  TaskStats stats;
  stats.distance_max_total = 54321;
  stats.distance_nominal = 1000;
  stats.distance_scored = 500;

  stats.reset();

  /* reset() must clear every distance field, including
     distance_max_total */
  ok1(stats.distance_max_total == 0);
  ok1(stats.distance_nominal == 0);
  ok1(stats.distance_scored == 0);

  return exit_status();
}
