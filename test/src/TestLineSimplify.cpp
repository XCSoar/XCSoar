// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Topography/LineSimplify.hpp"
#include "TestUtil.hpp"

static void
TestStraightRun()
{
  const ShapePoint src[] = {
    {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0},
  };
  std::vector<ShapePoint> points;
  std::vector<unsigned> counts;
  AppendSimplifiedLine(src, 5, 0.5f, points, counts);
  ok1(counts.size() == 1);
  ok1(counts[0] == 2);
  ok1(points.size() == 2);
  ok1(points[0] == src[0]);
  ok1(points[1] == src[4]);
}

static void
TestBendKept()
{
  const ShapePoint src[] = {
    {0, 0}, {1, 2}, {2, 0},
  };
  std::vector<ShapePoint> points;
  std::vector<unsigned> counts;
  AppendSimplifiedLine(src, 3, 0.5f, points, counts);
  ok1(counts.size() == 1);
  ok1(counts[0] == 3);
}

static void
TestShortStickDropped()
{
  const ShapePoint src[] = {
    {0, 0}, {0.2f, 0},
  };
  std::vector<ShapePoint> points;
  std::vector<unsigned> counts;
  AppendSimplifiedLine(src, 2, 0.5f, points, counts);
  ok1(counts.empty());
  ok1(points.empty());
}

int
main()
{
  plan_tests(9);
  TestStraightRun();
  TestBendKept();
  TestShortStickDropped();
  return exit_status();
}
