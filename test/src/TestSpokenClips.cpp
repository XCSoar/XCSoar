// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestSpokenClips.hpp"
#include "TestUtil.hpp"

int
main()
{
  plan_tests(N_FLARM_SPOKEN_ALERT
             + N_SPOKEN_AIRSPACE_ALERT
             + N_SPOKEN_VERTICAL_SPEED);

  TestFlarmSpokenAlert();
  TestSpokenAirspaceAlert();
  TestSpokenVerticalSpeed();

  return exit_status();
}
