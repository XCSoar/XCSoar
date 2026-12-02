// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Computer/ThermalRecency.hpp"

static constexpr unsigned N_TEST_LINE2D = 47 + 11;
void TestLine2D();

static constexpr unsigned N_TEST_QUADRILATERAL = 56;
void TestQuadrilateral();

static constexpr unsigned N_TEST_MATH_TABLES = THERMALRECENCY_SIZE;
void TestMathTables();
