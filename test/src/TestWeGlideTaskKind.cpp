// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "net/client/WeGlide/ListTasks.hpp"
#include "util/StringCompare.hxx"
#include "TestUtil.hpp"

static void
TestParse()
{
  ok1(WeGlide::ParseTaskKind("FR") == WeGlide::TaskKind::FREE);
  ok1(WeGlide::ParseTaskKind("FR4") == WeGlide::TaskKind::FREE4);
  ok1(WeGlide::ParseTaskKind("GL") == WeGlide::TaskKind::STRAIGHT_LINE);
  ok1(WeGlide::ParseTaskKind("TR") == WeGlide::TaskKind::TRIANGLE);
  ok1(WeGlide::ParseTaskKind("RT") == WeGlide::TaskKind::QUADRILATERAL);
  ok1(WeGlide::ParseTaskKind("OR") == WeGlide::TaskKind::OUT_AND_RETURN);
  ok1(WeGlide::ParseTaskKind("MTR") == WeGlide::TaskKind::MULTI_TRIANGLE);
  ok1(WeGlide::ParseTaskKind("MRT") == WeGlide::TaskKind::MULTI_QUADRILATERAL);

  /* the spec may grow codes XCSoar does not know yet */
  ok1(WeGlide::ParseTaskKind("XX") == WeGlide::TaskKind::UNKNOWN);
  ok1(WeGlide::ParseTaskKind("") == WeGlide::TaskKind::UNKNOWN);
  ok1(WeGlide::ParseTaskKind("fr") == WeGlide::TaskKind::UNKNOWN);
}

static void
TestToString()
{
  ok1(StringIsEqual(WeGlide::ToString(WeGlide::TaskKind::UNKNOWN), ""));
  ok1(StringIsEqual(WeGlide::ToString(WeGlide::TaskKind::FREE), "Free"));
  ok1(StringIsEqual(WeGlide::ToString(WeGlide::TaskKind::FREE4),
                    "Free (4 TP)"));
  ok1(StringIsEqual(WeGlide::ToString(WeGlide::TaskKind::STRAIGHT_LINE),
                    "Straight line"));
  ok1(StringIsEqual(WeGlide::ToString(WeGlide::TaskKind::TRIANGLE),
                    "Triangle"));
  ok1(StringIsEqual(WeGlide::ToString(WeGlide::TaskKind::QUADRILATERAL),
                    "Quadrilateral"));
  ok1(StringIsEqual(WeGlide::ToString(WeGlide::TaskKind::OUT_AND_RETURN),
                    "Out and return"));
  ok1(StringIsEqual(WeGlide::ToString(WeGlide::TaskKind::MULTI_TRIANGLE),
                    "Multi-triangle"));
  ok1(StringIsEqual(WeGlide::ToString(WeGlide::TaskKind::MULTI_QUADRILATERAL),
                    "Multi-quadrilateral"));
}

int main()
{
  plan_tests(20);

  TestParse();
  TestToString();

  return exit_status();
}
