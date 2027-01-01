// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Engine/Task/Shapes/FAITriangleRules.hpp"
#include "TestUtil.hpp"

int main()
{
  plan_tests(6);

  /* a leg of exactly 45% of the total is a valid large FAI triangle;
     both the double and the unsigned overload must agree */
  ok1(FAITriangleRules::CheckLargeTriangle(45.0, 28.0, 27.0));
  ok1(FAITriangleRules::CheckLargeTriangle(45u, 28u, 27u));

  /* 46% is too long */
  ok1(!FAITriangleRules::CheckLargeTriangle(46.0, 27.0, 27.0));
  ok1(!FAITriangleRules::CheckLargeTriangle(46u, 27u, 27u));

  /* shortest leg below 25% is invalid */
  ok1(!FAITriangleRules::CheckLargeTriangle(50.0, 26.0, 24.0));
  ok1(!FAITriangleRules::CheckLargeTriangle(50u, 26u, 24u));

  return exit_status();
}
