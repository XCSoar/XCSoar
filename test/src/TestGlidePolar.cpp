// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestUtil.hpp"
#include "GlideSolvers/GlidePolar.hpp"
#include "Units/System.hpp"

#include <cmath>
#include <cstdio>

class GlidePolarTest
{
  GlidePolar polar;

public:
  void Run();

private:
  void Init();
  void TestBasic();
  void TestBallast();
  void TestBallastOverload();
  void TestBugs();
  void TestMC();
  void TestSafetyMCPastCruise();
  void TestDensityRatio();
  void TestDensityRatioMC();
  void TestNextLegEqThermal();
};

void
GlidePolarTest::Init()
{
  // Set operational parameters before any method that calls Update()
  polar.bugs = 1;
  polar.mc = 0;

  // Polar 1 from PolarStore (206 Hornet)
  polar.SetCoefficients(PolarCoefficients(0.0022032, -0.08784,
                                          1.47), false);

  polar.SetReferenceMass(318, false);
  polar.SetEmptyMass(228, false);
  polar.SetCrewMass(90, false);
  polar.SetBallastRatio(100 / polar.reference_mass);

  polar.SetWingArea(9.8);

  // No ballast
  polar.SetBallastLitres(0);

  polar.SetMaxCruiseSpeed(Units::ToSysUnit(200, Unit::KILOMETER_PER_HOUR),
                          false);
}

void
GlidePolarTest::TestBasic()
{
  polar.Update();

  ok1(equals(polar.polar.a, polar.reference_polar.a));
  ok1(equals(polar.polar.b, polar.reference_polar.b));
  ok1(equals(polar.polar.c, polar.reference_polar.c));

  ok1(equals(polar.SinkRate(Units::ToSysUnit(80, Unit::KILOMETER_PER_HOUR)), 0.606));
  ok1(equals(polar.SinkRate(Units::ToSysUnit(120, Unit::KILOMETER_PER_HOUR)), 0.99));
  ok1(equals(polar.SinkRate(Units::ToSysUnit(160, Unit::KILOMETER_PER_HOUR)), 1.918));

  ok1(equals(polar.GetSinkRateAtMaxCruise(),
             polar.SinkRate(polar.GetMaxCruiseSpeed())));

  ok1(equals(polar.GetMinSinkSpeed(), 19.934640523));
  ok1(equals(polar.GetMinSinkRate(), polar.SinkRate(polar.GetMinSinkSpeed())));
  ok1(equals(polar.GetVTakeoff(), polar.GetMinSinkSpeed() / 2));

  ok1(equals(polar.GetMacCreadySpeed(), 25.830434162));
  ok1(equals(polar.GetMacCreadySinkRate(),
             polar.SinkRate(polar.GetMacCreadySpeed())));
  ok1(equals(polar.GetMacCreadyGlideRatio(),
             polar.GetMacCreadySpeed() / polar.GetMacCreadySinkRate()));

  ok1(equals(polar.GetTotalMass(), 318));
  ok1(equals(polar.GetWingLoading(), 32.448979592));
  ok1(equals(polar.GetBallastFraction(), 0));
  ok1(equals(polar.GetBallastLitres(), 0));
  ok1(polar.IsBallastable());
  ok1(!polar.HasBallast());
}

void
GlidePolarTest::TestBallast()
{
  polar.SetBallastFraction(0.25);

  ok1(equals(polar.GetBallastLitres(), 25));
  ok1(equals(polar.GetBallastFraction(), 0.25));

  polar.SetBallastLitres(50);

  ok1(equals(polar.GetBallastLitres(), 50));
  ok1(equals(polar.GetBallastFraction(), 0.5));
  ok1(equals(polar.GetTotalMass(), 368));
  ok1(equals(polar.GetWingLoading(), 37.551020408));
  ok1(polar.HasBallast());

  double loading_factor = sqrt(polar.GetTotalMass() / polar.reference_mass);
  ok1(equals(polar.polar.a, polar.reference_polar.a / loading_factor));
  ok1(equals(polar.polar.b, polar.reference_polar.b));
  ok1(equals(polar.polar.c, polar.reference_polar.c * loading_factor));

  ok1(equals(polar.SinkRate(Units::ToSysUnit(80, Unit::KILOMETER_PER_HOUR)),
             0.640739));
  ok1(equals(polar.SinkRate(Units::ToSysUnit(120, Unit::KILOMETER_PER_HOUR)),
             0.928976));
  ok1(equals(polar.SinkRate(Units::ToSysUnit(160, Unit::KILOMETER_PER_HOUR)),
             1.722908));

  ok1(equals(polar.GetMinSinkSpeed(), 21.44464));
  ok1(equals(polar.GetMacCreadySpeed(), 27.78703));

  polar.SetBallastLitres(0);
  ok1(!polar.HasBallast());
}

void
GlidePolarTest::TestBallastOverload()
{
  /* Matches ApplyExternalSettings BallastProcessTimer / LXNAV:
       overload = (empty + crew + water) / reference_mass
       water    = overload * reference_mass - crew - empty */
  constexpr double ref = 318;
  constexpr double empty = 228;
  constexpr double crew = 90;
  constexpr double water = 100;

  polar.SetReferenceMass(ref, false);
  polar.SetEmptyMass(empty, false);
  polar.SetCrewMass(crew, false);
  polar.SetMaxBallast(180);
  polar.SetBallastLitres(water);

  const double overload = polar.GetBallastOverload();
  ok1(equals(overload, (empty + crew + water) / ref));

  polar.SetBallastLitres(0);
  polar.SetBallastOverload(overload);
  ok1(equals(polar.GetBallastLitres(), water));

  /* Decode path used by ApplyExternalSettings for LXWP2 ballast */
  const double decoded_water =
    overload * ref - crew - empty;
  ok1(equals(decoded_water, water));

  /* Restore baseline for subsequent tests */
  Init();
  polar.Update();
}

void
GlidePolarTest::TestBugs()
{
  polar.SetBugs(0.75);
  ok1(equals(polar.GetBugs(), 0.75));

  ok1(equals(polar.polar.a, polar.reference_polar.a * 4 / 3));
  ok1(equals(polar.polar.b, polar.reference_polar.b * 4 / 3));
  ok1(equals(polar.polar.c, polar.reference_polar.c * 4 / 3));

  ok1(equals(polar.SinkRate(Units::ToSysUnit(80, Unit::KILOMETER_PER_HOUR)),
             0.808));
  ok1(equals(polar.SinkRate(Units::ToSysUnit(120, Unit::KILOMETER_PER_HOUR)),
             1.32));
  ok1(equals(polar.SinkRate(Units::ToSysUnit(160, Unit::KILOMETER_PER_HOUR)),
             2.557333));

  ok1(equals(polar.GetMinSinkSpeed(), 19.93464));
  ok1(equals(polar.GetMacCreadySpeed(), 25.83043));

  polar.SetBugs(1);
}

void
GlidePolarTest::TestMC()
{
  polar.SetMC(1);
  ok1(equals(polar.GetMacCreadySpeed(), 33.482780452));

  polar.SetMC(0);
  ok1(equals(polar.GetMacCreadySpeed(), 25.830434162));
}

void
GlidePolarTest::TestSafetyMCPastCruise()
{
  const double cruise = Units::ToSysUnit(120, Unit::KILOMETER_PER_HOUR);
  polar.SetDensityRatio(1.0);
  polar.SetMC(0);
  polar.SetMaxCruiseSpeed(cruise);

  polar.SetMC(4);
  const double expected = sqrt((polar.polar.c + 4) / polar.polar.a);
  ok1(expected > cruise);
  ok1(equals(polar.GetMacCreadySpeed(), cruise));
  ok1(equals(polar.GetMaxCruiseSpeed(), cruise));
  const double ld_at_cap = polar.GetMacCreadyGlideRatio();

  polar.SetMCLimitedByCruise(false);
  ok1(equals(polar.GetMacCreadySpeed(), expected));
  ok1(equals(polar.GetMacCreadySpeed(), polar.GetBestGlideRatioSpeed(0)));
  ok1(equals(polar.GetMaxCruiseSpeed(), cruise));
  ok1(polar.GetMacCreadyGlideRatio() < ld_at_cap);
  ok1(equals(polar.SpeedToFly(0, 0), cruise));

  polar.SetMCLimitedByCruise(true);
  ok1(equals(polar.GetMacCreadySpeed(), cruise));

  polar.SetMC(0);
  polar.SetMaxCruiseSpeed(Units::ToSysUnit(200, Unit::KILOMETER_PER_HOUR));
}

void
GlidePolarTest::TestDensityRatio()
{
  // Baseline values at sea level (density_ratio == 1.0 by default)
  polar.SetDensityRatio(1.0);
  const double vmin_sl    = polar.GetMinSinkSpeed();
  const double vbld_sl    = polar.GetMacCreadySpeed();
  const double sbld_sl    = polar.GetMacCreadySinkRate();
  const double bestld_sl  = polar.GetMacCreadyGlideRatio();
  const double sink80_sl  = polar.SinkRate(Units::ToSysUnit(80, Unit::KILOMETER_PER_HOUR));

  // Apply a density ratio representing high altitude (e.g. ~3500m MSL -> DR ~1.1)
  const double dr = 1.1;
  polar.SetDensityRatio(dr);

  // All optimal airspeeds scale by DR
  ok1(equals(polar.GetMinSinkSpeed(),    vmin_sl * dr));
  ok1(equals(polar.GetMacCreadySpeed(), vbld_sl * dr));

  // Sink rates at corresponding TAS scale by DR
  ok1(equals(polar.GetMacCreadySinkRate(), sbld_sl * dr));

  // Best L/D ratio (dimensionless) is preserved at altitude
  ok1(equals(polar.GetMacCreadyGlideRatio(), bestld_sl));

  // SinkRate(V_TAS) at altitude == DR * SinkRate_IAS(V_TAS / DR)
  // i.e. the same IAS as 80 km/h at sea level gives DR times the sea-level sink
  const double v_tas_80ias = Units::ToSysUnit(80, Unit::KILOMETER_PER_HOUR) * dr;
  ok1(equals(polar.SinkRate(v_tas_80ias), sink80_sl * dr));

  // SinkRate at the altitude-corrected VBestLD must equal SBestLD
  ok1(equals(polar.SinkRate(polar.GetMacCreadySpeed()),
             polar.GetMacCreadySinkRate()));

  // Reset to sea level: values must return to baseline
  polar.SetDensityRatio(1.0);
  ok1(equals(polar.GetMinSinkSpeed(),    vmin_sl));
  ok1(equals(polar.GetMacCreadySpeed(), vbld_sl));
}

void
GlidePolarTest::TestDensityRatioMC()
{
  /* With MC > 0 the MacCready setting is a true vertical speed and
     must not be scaled with the polar: VBestLD has to agree with the
     analytic ground-polar solution and with the STF solver. */
  const double dr = 1.1;

  for (const double mc : {0.5, 1.0, 2.0}) {
    polar.SetDensityRatio(1.0);
    polar.SetMC(mc);
    const double vbld_sl = polar.GetMacCreadySpeed();

    polar.SetDensityRatio(dr);

    // analytic optimum of w'(v) = (a/DR) v^2 + b v + c DR plus mc
    const double expected =
      sqrt((polar.polar.c * dr + mc) * dr / polar.polar.a);
    ok1(equals(polar.GetMacCreadySpeed(), expected));

    // consistent with GetBestGlideRatioSpeed() (no wind)
    ok1(equals(polar.GetMacCreadySpeed(), polar.GetBestGlideRatioSpeed(0)));

    // consistent with the STF solver (no netto, no wind)
    ok1(equals(polar.GetMacCreadySpeed(), polar.SpeedToFly(0, 0), 1000));

    // slower than naive scaling of the sea-level value
    ok1(polar.GetMacCreadySpeed() < vbld_sl * dr);

    // SinkRate at VBestLD is still SBestLD
    ok1(equals(polar.SinkRate(polar.GetMacCreadySpeed()),
               polar.GetMacCreadySinkRate()));
  }

  polar.SetDensityRatio(1.0);
  polar.SetMC(0);
}

void
GlidePolarTest::TestNextLegEqThermal()
{
  const double w = Units::ToSysUnit(30, Unit::KILOMETER_PER_HOUR);

  for (const double mc : {0.1, 1.5, 4.0}) {
    polar.SetMC(mc);

    ok1(equals(polar.GetNextLegEqThermal(0, 0), mc));
    ok1(equals(polar.GetNextLegEqThermal(w, w), mc));
    ok1(equals(polar.GetNextLegEqThermal(-w, -w), mc));

    ok1(polar.GetNextLegEqThermal(w, -w) < mc);
    ok1(polar.GetNextLegEqThermal(-w, w) > mc);
  }

  GlidePolar asw20(0);
  asw20.SetReferenceMass(377, false);
  asw20.SetEmptyMass(377, false);
  asw20.SetCrewMass(0, false);
  asw20.SetCoefficients(PolarCoefficients::From3VW(
      Units::ToSysUnit(116.2, Unit::KILOMETER_PER_HOUR),
      Units::ToSysUnit(174.3, Unit::KILOMETER_PER_HOUR),
      Units::ToSysUnit(213.04, Unit::KILOMETER_PER_HOUR),
      -0.77, -1.89, -3.3), false);
  asw20.SetMaxCruiseSpeed(75, false);
  asw20.Update();
  asw20.SetMC(1.5);

  const double primary = asw20.GetNextLegEqThermal(w, -w);
  const double secondary = asw20.GetNextLegEqThermal(-w, w);

  ok1(equals(asw20.GetNextLegEqThermal(w, w), asw20.GetMC()));
  ok1(equals(asw20.GetNextLegEqThermal(-w, -w), asw20.GetMC()));
  ok1(equals(primary, 0.59634));
  ok1(equals(secondary, 2.87184));
  ok1(primary > 0 && primary < asw20.GetMC());
  ok1(secondary > asw20.GetMC());

  polar.SetMC(0);
}

void
GlidePolarTest::Run()
{
  Init();
  TestBasic();
  TestBallast();
  TestBallastOverload();
  TestBugs();
  TestMC();
  TestSafetyMCPastCruise();
  TestDensityRatio();
  TestDensityRatioMC();
  TestNextLegEqThermal();
}

/**
 * Without a plane there is no glider: neither a polar that could be
 * flown nor its masses.  The settings are kept.
 */
static void
TestNullPolar()
{
  const GlidePolar polars[] = {GlidePolar(), GlidePolar(0),
                               GlidePolar::Invalid()};
  for (const auto &polar : polars) {
    ok1(!polar.IsValid());
    ok1(!polar.IsBallastable());
    ok1(polar.GetTotalMass() == 0);
    ok1(polar.GetMaxBallast() == 0);
  }

  const GlidePolar polar(1.5, 0.9, 20);
  ok1(!polar.IsValid());
  ok1(equals(polar.GetMC(), 1.5));
  ok1(equals(polar.GetBugs(), 0.9));
  ok1(equals(polar.GetBallastLitres(), 20));

  /* a fraction of an empty capacity is 0 litres */
  GlidePolar empty;
  empty.SetBallastFraction(1);
  ok1(equals(empty.GetBallastLitres(), 0));
}

int main()
{
  plan_tests(69 + 3 + 21 + 9 + 17);

  GlidePolarTest test;
  test.Run();
  TestNullPolar();

  return exit_status();
}
