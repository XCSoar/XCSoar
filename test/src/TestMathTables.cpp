// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestMath.hpp"
#include "Math/FastMath.hpp"
#include "Computer/ThermalRecency.hpp"
#include "TestUtil.hpp"

void
TestMathTables()
{
  for (unsigned i = 0; i < THERMALRECENCY_SIZE; ++i)
    ok1((int)(thermal_fn(i) * 1024 * 1024) ==
        (int)(thermal_recency_fn(i) * 1024 * 1024));
}
