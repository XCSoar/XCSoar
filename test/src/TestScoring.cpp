// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestScoring.hpp"
#include "TestUtil.hpp"

int
main()
{
  plan_tests(N_WEGLIDE_SCORING
             + N_NET_COUPE_SCORING
             + N_DMST_SCORING);

  TestWeglideScoring();
  TestNetCoupeScoring();
  TestDMStScoring();

  return exit_status();
}
