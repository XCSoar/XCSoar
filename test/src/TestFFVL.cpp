// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Tracking/FFVL/Client.hpp"
#include "Geo/GeoPoint.hpp"
#include "TestUtil.hpp"
#include "util/StringAPI.hxx"

#include <chrono>

using namespace FFVL;

static void
TestSerializePosition()
{
  Fix fix;
  fix.timestamp = std::chrono::system_clock::from_time_t(1700000000);
  fix.location = GeoPoint(Angle::Degrees(6.25), Angle::Degrees(45.5));
  fix.altitude = 1234;
  fix.heading = 90;
  fix.heading_available = true;
  fix.flying = true;

  auto json = SerializePosition(fix);
  ok1(StringFind(json.c_str(), "\"ts\":1700000000") != nullptr);
  /* doubles serialise in scientific notation; check the mantissa */
  ok1(StringFind(json.c_str(), "\"latitude\":4.55") != nullptr);
  ok1(StringFind(json.c_str(), "\"longitude\":6.25") != nullptr);
  ok1(StringFind(json.c_str(), "\"heading\":90") != nullptr);
  ok1(StringFind(json.c_str(), "\"altitude\":1234") != nullptr);
  ok1(StringFind(json.c_str(), "\"flying_state\":1") != nullptr);

  /* an unknown heading must be omitted, not sent as North (0) */
  fix.heading_available = false;
  fix.heading = 0;
  json = SerializePosition(fix);
  ok1(StringFind(json.c_str(), "heading") == nullptr);

  /* ...but a real northbound heading is kept */
  fix.heading_available = true;
  fix.heading = 0;
  json = SerializePosition(fix);
  ok1(StringFind(json.c_str(), "\"heading\":0") != nullptr);

  /* a negative altitude is omitted */
  fix.altitude = -1;
  json = SerializePosition(fix);
  ok1(StringFind(json.c_str(), "altitude") == nullptr);

  /* on the ground */
  fix.flying = false;
  json = SerializePosition(fix);
  ok1(StringFind(json.c_str(), "\"flying_state\":0") != nullptr);
}

int main()
{
  plan_tests(10);

  TestSerializePosition();

  return exit_status();
}
