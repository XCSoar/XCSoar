// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestFlat.hpp"
#include "TestUtil.hpp"

int
main()
{
  plan_tests(N_FLAT_POINT
             + N_FLAT_LINE
             + N_FLAT_GEO_POINT);

  TestFlatPoint();
  TestFlatLine();
  TestFlatGeoPoint();

  return exit_status();
}
