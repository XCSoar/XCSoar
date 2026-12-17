// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Engine/Route/ReachResult.hpp"
#include "TestUtil.hpp"

int main()
{
  plan_tests(5);

  ReachResult r{};
  r.terrain_valid = ReachResult::Validity::VALID;

  /* direct == 0 must not crash (division by zero) */
  r.direct = 0;
  r.terrain = 100;
  ok1(!r.IsDeltaConsiderable());

  /* delta 100 of 1000 m = 10% > 5% */
  r.direct = 1000;
  r.terrain = 900;
  ok1(r.IsDeltaConsiderable());

  /* delta 10 of 1000 m = 1% <= 5% */
  r.direct = 1000;
  r.terrain = 990;
  ok1(!r.IsDeltaConsiderable());

  /* delta below 10 m is never considerable */
  r.direct = 1000;
  r.terrain = 995;
  ok1(!r.IsDeltaConsiderable());

  /* invalid terrain is never considerable */
  r.terrain_valid = ReachResult::Validity::INVALID;
  r.terrain = 0;
  ok1(!r.IsDeltaConsiderable());

  return exit_status();
}
