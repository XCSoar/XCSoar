// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Contests.hpp"
#include "../Settings.hpp"
#include "util/Macros.hpp"

static const char *const contest_to_string[] = {
  "OLC Sprint",
  "OLC FAI",
  "OLC Classic",
  "OLC League",
  "OLC Plus",
  "XContest",
  "DHV-XC",
  "SIS-AT",
  "DMSt",
  "WeGlide FREE",
  "WeGlide Distance",
  "WeGlide FAI",
  "WeGlide O&R",
  "Charron",
  "FFVV NetCoupe",
  "None",
};

static_assert(
    ARRAY_SIZE(contest_to_string) == unsigned(Contest::NONE) + 1,
    "contest_to_string must follow Contest enum order");

const char*
ContestToString(Contest contest) noexcept
{
  unsigned i = (unsigned)contest;
  return i < ARRAY_SIZE(contest_to_string)
    ? contest_to_string[i]
    : nullptr;
}

int
GetMainContestSolution(Contest contest) noexcept
{
  switch (contest) {
  case Contest::OLC_LEAGUE:
    /* the league result, not the classic one it is cut from */
  case Contest::OLC_PLUS:
    /* the classic path; the combined score adds the FAI triangle */
  case Contest::XCONTEST:
  case Contest::DHV_XC:
    /* the free flight; the triangle is a separate result */
    return 0;

  default:
    return -1;
  }
}
