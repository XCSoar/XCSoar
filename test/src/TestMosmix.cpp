// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestMosmix.hpp"
#include "TestUtil.hpp"

int
main()
{
  plan_tests(N_MOSMIX_STATION
             + N_MOSMIX_FORECAST
             + N_MOSMIX_AUTO_UPDATE);

  TestMosmixStation();
  TestMosmixForecast();
  TestMosmixAutoUpdate();

  return exit_status();
}
