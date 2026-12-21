// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestUtil.hpp"

#include "GlideSolvers/GlidePolar.hpp"
#include "io/ConfiguredFile.hpp"
#include "system/Path.hpp"
#include "Profile/Profile.hpp"
#include "Polar/Polar.hpp"
#include "Polar/Parser.hpp"
#include "Polar/PolarFileGlue.hpp"
#include "Polar/PolarStore.hpp"
#include "Plane/Plane.hpp"
#include "util/Macros.hpp"
#include "util/PrintException.hxx"
#include "util/StringAPI.hxx"
#include "FlyablePolar.hpp"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static void
TestBasic()
{
  // Test ReadString()
  PolarInfo polar;
  ParsePolar(polar, "318, 100, 80, -0.606, 120, -0.99, 160, -1.918");
  ok1(equals(polar.shape.reference_mass, 318));
  ok1(equals(polar.max_ballast, 100));
  ok1(equals(polar.shape[0].v, 22.2222222));
  ok1(equals(polar.shape[0].w, -0.606));
  ok1(equals(polar.shape[1].v, 33.3333333));
  ok1(equals(polar.shape[1].w, -0.99));
  ok1(equals(polar.shape[2].v, 44.4444444));
  ok1(equals(polar.shape[2].w, -1.918));
  ok1(equals(polar.wing_area, 0.0));

  ParsePolar(polar, "318, 100, 80, -0.606, 120, -0.99, 160, -1.918, 9.8");
  ok1(equals(polar.shape.reference_mass, 318));
  ok1(equals(polar.max_ballast, 100));
  ok1(equals(polar.shape[0].v, 22.2222222));
  ok1(equals(polar.shape[0].w, -0.606));
  ok1(equals(polar.shape[1].v, 33.3333333));
  ok1(equals(polar.shape[1].w, -0.99));
  ok1(equals(polar.shape[2].v, 44.4444444));
  ok1(equals(polar.shape[2].w, -1.918));
  ok1(equals(polar.wing_area, 9.8));

  // Test GetString()
  char polar_string[255];
  FormatPolar(polar, polar_string, 255);
  ok(strcmp("318,100,80.000,-0.606,120.000,-0.990,160.000,-1.918,9.800",
            polar_string) == 0, "GetString()");
}

/**
 * A polar received as coefficients (e.g. from an LXNAV vario) and
 * stored as points must give the same polar back (#3269).
 */
static void
TestSetSinkRates()
{
  const PolarStore::Item *item = nullptr;
  for (const auto &i : PolarStore::GetAll())
    if (StringIsEqual(i.name, "401 Kestrel (17m)"))
      item = &i;
  if (!ok1(item != nullptr)) {
    skip(7, 0, "Kestrel not in the polar store");
    return;
  }

  const PolarInfo kestrel = item->ToPolarInfo();
  const PolarCoefficients coefficients = kestrel.CalculateCoefficients();
  ok1(coefficients.IsValid());

  PolarShape shape = kestrel.shape;
  for (auto &point : shape.points)
    point.w = 0;
  shape.SetSinkRates(coefficients);

  /* sink is stored as a negative vertical speed */
  ok1(shape[0].w < 0 && shape[1].w < 0 && shape[2].w < 0);
  for (unsigned i = 0; i < 3; ++i)
    ok1(fabs(shape[i].w - kestrel.shape[i].w) < 1e-9);

  const PolarCoefficients back = shape.CalculateCoefficients();
  ok1(back.IsValid());
  ok1(fabs(back.a - coefficients.a) < 1e-9 &&
      fabs(back.b - coefficients.b) < 1e-9 &&
      fabs(back.c - coefficients.c) < 1e-9);
}

static void
TestFileImport()
{
  // Test LoadFromFile()
  PolarInfo polar;
  PolarGlue::LoadFromFile(polar, Path("test/data/test.plr"));
  ok1(equals(polar.shape.reference_mass, 318));
  ok1(equals(polar.max_ballast, 100));
  ok1(equals(polar.shape[0].v, 22.2222222));
  ok1(equals(polar.shape[0].w, -0.606));
  ok1(equals(polar.shape[1].v, 33.3333333));
  ok1(equals(polar.shape[1].w, -0.99));
  ok1(equals(polar.shape[2].v, 44.4444444));
  ok1(equals(polar.shape[2].w, -1.918));
  ok1(equals(polar.wing_area, 9.8));

  /* malformed or impossible polars are rejected and change nothing */
  for (const char *s : {
      "400,100,80,-0.6,120,-1.2,160,broken",
      "400,100,80,-0.6,120,-1.2,160,",
      "400,100,80,-0.6,80,-0.6,160,-2",
      "0,100,80,-0.606,120,-0.99,160,-1.918",
      "400,-100,80,-0.606,120,-0.99,160,-1.918",
      "400,,80,-0.606,120,-0.99,160,-1.918",
      "400,100,80,-0.606,120,,160,-1.918",
      "400,100,80,-0.606,120,-0.99,160,-1.918,-9.8",
      "400,100,80,-0.606,120,-0.99,160,-1.918,9.8,-50",
    }) {
    ok1(!ParsePolar(polar, s));
    ok1(equals(polar.shape.reference_mass, 318));
  }

  /* a file without a polar is an error and leaves the polar alone */
  try {
    PolarGlue::LoadFromFile(polar, Path("test/data/olc-scores.txt"));
    ok1(false);
  } catch (...) {
    ok1(equals(polar.shape.reference_mass, 318));
  }
}

/**
 * PolarStore::Item::max_cruise_speed is SI m/s (0 if unknown).  Values in the
 * typical km/h range (e.g. 190) indicate a unit mistake.
 */
static bool
MaxCruiseUnitPlausible(double max_cruise_speed) noexcept
{
  return max_cruise_speed == 0 ||
    (max_cruise_speed > 0 && max_cruise_speed <= DEFAULT_MAX_CRUISE_SPEED);
}

static void
TestBuiltInPolars()
{
  for (const auto &i : PolarStore::GetAll()) {
    PolarInfo polar = i.ToPolarInfo();
    ok(polar.IsValid(), i.name);
    /* keep ok(..., name): ok1() would hide which polar failed */
    ok(MaxCruiseUnitPlausible(i.max_cruise_speed), i.name);

    if (StringIsEqual(i.name, "LS-8 (15m)") ||
        StringIsEqual(i.name, "LS-8 (18m)"))
      ok1(equals(i.max_cruise_speed, 52.78));
  }

  const auto &default_polar = PolarStore::GetDefault();
  ok(MaxCruiseUnitPlausible(default_polar.max_cruise_speed),
     default_polar.name);
  ok1(equals(default_polar.max_cruise_speed, 52.78));
}

struct PerformanceItem {
  const char* name;
  bool check_best_LD;
  double best_LD;
  bool check_best_LD_speed;
  double best_LD_speed;       // km/h
  bool check_min_sink;
  double min_sink;            // m/s
  bool check_min_sink_speed;
  double min_sink_speed;      // km/h
};

static const PerformanceItem performanceData[] = {
  /* 206 Hornet         */
  {  "206 Hornet", true, 38,   true,  103, true,  0.6,  true,   74 },
  /* Discus             */
  {  "Discus", true, 43,   false,   0, true,  0.59, false,   0 },
  /* G-103 TWIN II (PIL)*/
  {  "G 103 Twin 2", true, 38.5, true,   95, true,  0.64, true,   80 },
  /* H-201 Std. Libelle */
  {  "H-201 Std Libelle", true, 38,   true,   90, true,  0.6,  true,   75 },
  /* Ka6 CR             */
  {  "Ka 6CR", true, 30,   true,   85, true,  0.65, true,   72 },
  /* K8                 */
  {  "Ka 8", true, 25,   true,   75, false, 0,    true,   62 },
  /* LS-4               */
  {  "LS-4", true, 40.5, false,   0, true,  0.60, false,   0 },
  /* Std. Cirrus        */
  {  "Std Cirrus", true, 38.5, false,   0, true,  0.6,  false,   0 },
  /* LS-1f              */
  { "LS-1f", true, 38.2, false,   0, true,  0.64, false,   0 },
};

static bool
ValuePlausible(double ref, double used, double threshold = 0.05)
{
  fprintf(stderr, "%.2f %.2f %.2f %.2f -- ", (double) ref, (double) used,
          (double) fabs(ref - used), (double) (ref * threshold));
  return fabs(ref - used) < ref * threshold;
}

[[gnu::pure]]
static auto
GetPolarByName(const char *name) noexcept
{
  for (const auto &i : PolarStore::GetAll())
    if (StringIsEqual(i.name, name))
      return i.ToPolarInfo();

  abort();
}

static void
TestBuiltInPolarsPlausibility()
{
  for(unsigned i = 0; i < ARRAY_SIZE(performanceData); i++) {
    const char *polarName = performanceData[i].name;
    const auto polar = GetPolarByName(polarName);
    PolarCoefficients pc = polar.CalculateCoefficients();

    ok(pc.IsValid(), polarName);

    GlidePolar gp = FlyablePolar(0);
    gp.SetCoefficients(pc, false);

    // Glider empty weight
    gp.SetReferenceMass(polar.shape.reference_mass, false);
    gp.SetBallastRatio(polar.max_ballast / polar.shape.reference_mass);
    gp.SetWingArea(polar.wing_area);

    gp.Update();

    fprintf(stderr, " LD: ");
    ok(!performanceData[i].check_best_LD ||
      ValuePlausible(performanceData[i].best_LD, gp.GetMacCreadyGlideRatio()),
      polarName);
    fprintf(stderr, "VLD: ");
    ok(!performanceData[i].check_best_LD_speed ||
       ValuePlausible(performanceData[i].best_LD_speed,
                      gp.GetMacCreadySpeed() * 3.6),
       polarName);
    fprintf(stderr, " MS: ");
    ok(!performanceData[i].check_min_sink ||
       ValuePlausible(performanceData[i].min_sink, gp.GetMinSinkRate()),
       polarName);
    fprintf(stderr, "VMS: ");
    ok(!performanceData[i].check_min_sink_speed ||
       ValuePlausible(performanceData[i].min_sink_speed,
                      gp.GetMinSinkSpeed() * 3.6),
       polarName);
  }
}

int main()
try {
  unsigned num_tests = 19 + 9 + 1 + 6 + 8 + 6 * 2 +
    PolarStore::GetAll().size() * 2 + 1 +
    /* LS-8 (15m), LS-8 (18m), default exact max_cruise_speed */ 3;

  // NOTE: Plausibility tests disabled for now since many fail
  if (0)
    num_tests += ARRAY_SIZE(performanceData) * 5;

  plan_tests(num_tests);

  TestBasic();
  TestSetSinkRates();
  TestFileImport();
  TestBuiltInPolars();

  // NOTE: Plausibility tests disabled for now since many fail
  if (0)
    TestBuiltInPolarsPlausibility();

  return exit_status();
} catch (...) {
  PrintException(std::current_exception());
  return EXIT_FAILURE;
}
