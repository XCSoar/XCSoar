// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestEumetview.hpp"
#include "TestUtil.hpp"

int
main()
{
  plan_tests(N_EUMETVIEW_SATELLITE
             + N_EUMETVIEW_ENHANCE);

  TestEumetviewSatellite();
  TestEumetviewEnhance();

  return exit_status();
}
