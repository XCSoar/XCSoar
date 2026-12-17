// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Airspace/Airspaces.hpp"
#include "Engine/Airspace/AirspaceCircle.hpp"
#include "Engine/Airspace/AirspaceInterceptSolution.hpp"
#include "Engine/Airspace/AirspaceWarning.hpp"
#include "Engine/Airspace/AirspaceWarningManager.hpp"
#include "Engine/GlideSolvers/GlidePolar.hpp"
#include "Engine/Navigation/Aircraft.hpp"
#include "Engine/Task/Stats/TaskStats.hpp"
#include "Radio/TransponderCode.hpp"
#include "TestUtil.hpp"
#include "time/FloatDuration.hxx"

#include <chrono>
#include <memory>
#include <string>

static constexpr AirspaceAltitude
Msl(double altitude) noexcept
{
  AirspaceAltitude a{};
  a.reference = AltitudeReference::MSL;
  a.altitude = altitude;
  return a;
}

static AirspacePtr
MakeAirspace(AirspaceClass cls,
             const char *name,
             const char *station_name = "",
             AirspaceAltitude base = Msl(0),
             AirspaceAltitude top = Msl(1000))
{
  ok1(name != nullptr);
  ok1(station_name != nullptr);
  if (name == nullptr || station_name == nullptr)
    return nullptr;

  auto airspace = std::make_shared<AirspaceCircle>(
    GeoPoint{Angle::Degrees(8), Angle::Degrees(50)}, 1000);

  airspace->SetProperties(std::string{name},
                          false,                      // has_activation_time
                          BrokenDateTime::Invalid(),  // activation start time
                          BrokenDateTime::Invalid(),  // activation end time
                          true,                       // active_today, with activation time
                          false,                      // never_active, with activation time
                          std::string{station_name},
                          TransponderCode::Null(),
                          cls, cls, base, top);
  return airspace;
}

static void
TestNonNotamAckDayClear()
{
  Airspaces airspaces;
  const auto airspace = MakeAirspace(AirspaceClass::CLASSC, "Class C Test");
  airspaces.Add(airspace);
  airspaces.Optimise();

  AirspaceWarningConfig config;
  config.SetDefaults();

  AirspaceWarningManager manager(config, airspaces);

  manager.AcknowledgeDay(airspace, true);
  ok1(manager.GetAckDay(*airspace));
  const auto *warning = manager.GetWarningPtr(*airspace);
  ok1(warning != nullptr);
  ok1(warning != nullptr && warning->GetAckDay());

  manager.AcknowledgeDay(airspace, false);
  ok1(!manager.GetAckDay(*airspace));
  ok1(manager.GetWarningPtr(*airspace) != nullptr &&
      !manager.GetWarningPtr(*airspace)->GetAckDay());
}

static void
TestNotamAckDayClearAfterRefresh()
{
  Airspaces airspaces;
  const auto airspace = MakeAirspace(AirspaceClass::NOTAM, "NOTAM Test",
                                     "A1234/26");
  airspaces.Add(airspace);
  airspaces.Optimise();

  AirspaceWarningConfig config;
  config.SetDefaults();

  AirspaceWarningManager manager(config, airspaces);

  manager.AcknowledgeDay(airspace, true);
  ok1(manager.GetAckDay(*airspace));
  const auto *warning = manager.GetWarningPtr(*airspace);
  ok1(warning != nullptr);
  ok1(warning != nullptr && warning->GetAckDay());

  const auto refreshed = MakeAirspace(AirspaceClass::NOTAM, "NOTAM Test",
                                      "A1234/26");
  ok1(manager.GetWarningPtr(*refreshed) == nullptr);
  ok1(manager.GetAckDay(*refreshed));

  manager.AcknowledgeDay(refreshed, false);
  ok1(!manager.GetAckDay(*airspace));
  ok1(!manager.GetAckDay(*refreshed));
  ok1(manager.GetWarningPtr(*airspace) != nullptr &&
      !manager.GetWarningPtr(*airspace)->GetAckDay());
}

static void
TestNotamAckDayClearSiblings()
{
  Airspaces airspaces;
  const auto first = MakeAirspace(AirspaceClass::NOTAM, "NOTAM Test 1",
                                  "A2345/26");
  const auto second = MakeAirspace(AirspaceClass::NOTAM, "NOTAM Test 2",
                                   "A2345/26");
  airspaces.Add(first);
  airspaces.Add(second);
  airspaces.Optimise();

  AirspaceWarningConfig config;
  config.SetDefaults();

  AirspaceWarningManager manager(config, airspaces);

  manager.AcknowledgeDay(first, true);
  (void)manager.GetWarning(second);
  auto *first_warning = manager.GetWarningPtr(*first);
  auto *second_warning = manager.GetWarningPtr(*second);

  ok1(first_warning != nullptr);
  ok1(second_warning != nullptr);
  ok1(first_warning != nullptr && first_warning->GetAckDay());
  ok1(second_warning != nullptr && second_warning->GetAckDay());

  manager.AcknowledgeDay(first, false);
  ok1(!manager.GetAckDay(*first));
  ok1(!manager.GetAckDay(*second));
  ok1(first_warning != nullptr && !first_warning->GetAckDay());
  ok1(second_warning != nullptr && !second_warning->GetAckDay());
}

static AirspaceInterceptSolution
MakeSolution(double distance, double seconds) noexcept
{
  AirspaceInterceptSolution sol = AirspaceInterceptSolution::Invalid();
  sol.location = GeoPoint{Angle::Degrees(8), Angle::Degrees(50)};
  sol.distance = distance;
  sol.altitude = 500;
  sol.elapsed_time = FloatDuration{seconds};
  return sol;
}

static void
TestAckClearsActiveImmediately()
{
  Airspaces airspaces;
  const auto inside_as = MakeAirspace(AirspaceClass::CLASSC, "Inside");
  const auto near_as = MakeAirspace(AirspaceClass::CLASSD, "Near");
  airspaces.Add(inside_as);
  airspaces.Add(near_as);
  airspaces.Optimise();

  AirspaceWarningConfig config;
  config.SetDefaults();
  AirspaceWarningManager manager(config, airspaces);

  const auto inside_sol = MakeSolution(0, 5);
  const auto near_sol = MakeSolution(2000, 20);
  auto &inside = manager.GetWarning(inside_as);
  inside.UpdateSolution(AirspaceWarning::WARNING_INSIDE, inside_sol);
  auto &nearby = manager.GetWarning(near_as);
  nearby.UpdateSolution(AirspaceWarning::WARNING_GLIDE, near_sol);

  const auto ack = std::chrono::seconds{30};
  const auto step = std::chrono::seconds{1};
  ok1(inside.WarningLive(ack, step));
  ok1(nearby.WarningLive(ack, step));
  ok1(inside.IsActive());
  ok1(nearby.IsActive());

  manager.AcknowledgeInside(inside_as);
  ok1(!inside.IsActive());
  ok1(nearby.IsActive());
  ok1(&manager.begin()->GetAirspace() == near_as.get());

  /* The next warning cycle must not report the ack again. */
  inside.SaveState();
  inside.UpdateSolution(AirspaceWarning::WARNING_INSIDE, inside_sol);
  ok1(inside.WarningLive(ack, step));
  ok1(!inside.ChangedState());
  ok1(!inside.IsActive());

  manager.SetCleared(near_as, true);
  ok1(!nearby.IsActive());
  ok1(&manager.begin()->GetAirspace() == inside_as.get());

  manager.SetCleared(near_as, false);
  ok1(nearby.IsActive());
  ok1(&manager.begin()->GetAirspace() == near_as.get());

  manager.Acknowledge(near_as);
  ok1(!nearby.IsActive());
  ok1(!inside.IsActive());
}

static void
TestEraseIfLeavesNotam()
{
  Airspaces airspaces;
  const auto class_c = MakeAirspace(AirspaceClass::CLASSC, "Class C Test");
  const auto notam = MakeAirspace(AirspaceClass::NOTAM, "NOTAM Test",
                                  "A1234/26");
  airspaces.Add(class_c);
  notam->SetOrigin(AirspaceOrigin::NOTAM);
  airspaces.Add(notam);
  airspaces.Optimise();

  ok1(airspaces.GetSize() == 2);

  AirspaceWarningConfig config;
  config.SetDefaults();
  AirspaceWarningManager manager(config, airspaces);
  manager.AcknowledgeDay(notam, true);
  ok1(manager.GetAckDay(*notam));

  const Serial serial_before = airspaces.GetSerial();
  airspaces.EraseOrigin(AirspaceOrigin::FILE);

  ok1(airspaces.GetSerial() != serial_before);
  airspaces.Optimise();
  ok1(airspaces.GetSize() == 1);

  const AbstractAirspace *found = nullptr;
  unsigned remaining = 0;
  for (const auto &i : airspaces.QueryAll()) {
    ++remaining;
    found = &i.GetAirspace();
  }
  ok1(remaining == 1 && found == notam.get());
  ok1(manager.GetAckDay(*notam));
}

static void
TestAckDayClearedWithEmptyDatabase()
{
  Airspaces airspaces;
  const auto airspace = MakeAirspace(AirspaceClass::CLASSC, "Class C");
  const auto notam = MakeAirspace(AirspaceClass::NOTAM, "NOTAM", "B1234/26");
  airspaces.Add(airspace);
  airspaces.Add(notam);
  airspaces.Optimise();

  AirspaceWarningConfig config;
  config.SetDefaults();
  AirspaceWarningManager manager(config, airspaces);

  AircraftState state{};
  state.location = GeoPoint{Angle::Degrees(8), Angle::Degrees(50)};

  manager.AcknowledgeDay(airspace, true);
  manager.AcknowledgeDay(notam, true);
  ok1(manager.GetAckDay(*airspace));

  /* A time jump keeps Ack Day. An empty database does not. */
  manager.Reset(state);
  ok1(manager.GetAckDay(*airspace));

  airspaces.Clear();
  ok1(manager.Update(state, GlidePolar(), TaskStats{}, false,
                     std::chrono::seconds{1}));
  ok1(!manager.GetAckDay(*airspace));

  const auto reloaded = MakeAirspace(AirspaceClass::NOTAM, "NOTAM",
                                     "B1234/26");
  ok1(manager.GetAckDay(*reloaded));
  ok1(!manager.Update(state, GlidePolar(), TaskStats{}, false,
                      std::chrono::seconds{1}));
}

static void
TestAckDayDropsRemovedAirspace()
{
  Airspaces airspaces;
  const auto kept = MakeAirspace(AirspaceClass::CLASSC, "Kept");
  const auto removed = MakeAirspace(AirspaceClass::CLASSC, "Removed");
  const auto notam = MakeAirspace(AirspaceClass::NOTAM, "NOTAM", "C1234/26");
  airspaces.Add(kept);
  airspaces.Add(removed);
  airspaces.Add(notam);
  airspaces.Optimise();

  AirspaceWarningConfig config;
  config.SetDefaults();
  AirspaceWarningManager manager(config, airspaces);

  manager.AcknowledgeDay(kept, true);
  manager.AcknowledgeDay(removed, true);
  manager.AcknowledgeDay(notam, true);

  /* A NOTAM refresh keeps the file airspace and replaces the NOTAM. */
  Airspaces rebuilt;
  rebuilt.Add(kept);
  const auto arrived = MakeAirspace(AirspaceClass::CLASSC, "Arrived");
  const auto refreshed = MakeAirspace(AirspaceClass::NOTAM, "NOTAM",
                                      "C1234/26");
  rebuilt.Add(arrived);
  rebuilt.Add(refreshed);
  rebuilt.Optimise();
  airspaces.Swap(rebuilt);

  ok1(manager.GetAckDay(*kept));
  ok1(!manager.GetAckDay(*arrived));
  ok1(manager.GetAckDay(*refreshed));

  AircraftState state{};
  state.location = GeoPoint{Angle::Degrees(8), Angle::Degrees(50)};
  manager.Reset(state);

  ok1(manager.GetAckDay(*kept));
  ok1(!manager.GetAckDay(*removed));
  ok1(manager.GetAckDay(*refreshed));
}

/**
 * Acknowledging an airspace for the day also acknowledges the other
 * airspaces the aircraft is in that share its height band.  The band of
 * a limit above ground must use the known terrain.
 */
static void
TestAckDayBandAboveGround()
{
  /* GND to 1000 m AGL, over terrain at 2000 m */
  AirspaceAltitude ground{};
  ground.reference = AltitudeReference::AGL;
  ground.altitude_above_terrain = -1;
  AirspaceAltitude agl_top{};
  agl_top.reference = AltitudeReference::AGL;
  agl_top.altitude_above_terrain = 1000;
  agl_top.altitude = 1000;

  Airspaces airspaces;
  const auto acked = MakeAirspace(AirspaceClass::CLASSD, "AGL", "",
                                  ground, agl_top);
  const auto other = MakeAirspace(AirspaceClass::CLASSC, "MSL", "",
                                  Msl(1500), Msl(2200));
  airspaces.Add(acked);
  airspaces.Add(other);
  airspaces.Optimise();

  AirspaceWarningConfig config;
  config.SetDefaults();
  AirspaceWarningManager manager(config, airspaces);

  AircraftState state{};
  state.Reset();
  state.location = GeoPoint{Angle::Degrees(8), Angle::Degrees(50)};
  state.altitude = 2100;
  state.altitude_agl = 100;
  state.altitude_agl_available = true;
  manager.Update(state, GlidePolar(), TaskStats{}, false,
                 std::chrono::seconds{1});

  manager.GetWarning(other).UpdateSolution(AirspaceWarning::WARNING_INSIDE,
                                           MakeSolution(0, 5));

  /* the band is 2000 to 3000 m and overlaps 1500 to 2200 m */
  manager.AcknowledgeDay(acked, true);
  ok1(manager.GetAckDay(*other));
}

int
main()
{
  plan_tests(31 + 20 + 10 + 12 + 16 + 5);

  TestNonNotamAckDayClear();
  TestNotamAckDayClearAfterRefresh();
  TestNotamAckDayClearSiblings();
  TestAckClearsActiveImmediately();
  TestEraseIfLeavesNotam();
  TestAckDayClearedWithEmptyDatabase();
  TestAckDayDropsRemovedAirspace();
  TestAckDayBandAboveGround();

  return exit_status();
}
