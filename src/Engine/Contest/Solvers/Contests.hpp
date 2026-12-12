// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>
enum class Contest : uint8_t;

[[gnu::const]]
const char *
ContestToString(Contest contest) noexcept;

/**
 * The index of the ContestStatistics solution whose path, distance
 * and speed are reported as the result of this contest, or -1 for the
 * best-scoring one.
 */
[[gnu::const]]
int
GetMainContestSolution(Contest contest) noexcept;
