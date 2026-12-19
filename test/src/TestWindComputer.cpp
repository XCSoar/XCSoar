// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Computer/Wind/Computer.hpp"
#include "Computer/Wind/Settings.hpp"
#include "NMEA/Derived.hpp"
#include "NMEA/Info.hpp"
#include "TestUtil.hpp"

using Source = DerivedInfo::WindSource;

static constexpr SpeedVector EXTERNAL{Angle::Degrees(90), 5};
static constexpr SpeedVector ESTIMATED{Angle::Degrees(180), 10};
static constexpr SpeedVector MANUAL{Angle::Degrees(270), 15};

static constexpr TimeStamp
At(double seconds) noexcept
{
  return TimeStamp{FloatDuration{seconds}};
}

struct Fixture {
  WindComputer computer;
  WindSettings settings;
  NMEAInfo basic;
  DerivedInfo calculated;

  Fixture() noexcept {
    computer.Reset();
    settings.SetDefaults();
    basic.Reset();
    calculated.Reset();
  }

  void SetExternal(double time) noexcept {
    basic.external_wind = EXTERNAL;
    basic.external_wind_available.Update(At(time));
  }

  void SetEstimated(double time) noexcept {
    calculated.estimated_wind = ESTIMATED;
    calculated.estimated_wind_available.Update(At(time));
  }

  void SetManual(double time) noexcept {
    settings.manual_wind = MANUAL;
    settings.manual_wind_available.Update(At(time));
  }

  bool Selects(Source source, const SpeedVector &wind) noexcept {
    computer.Select(settings, basic, calculated);
    return calculated.wind_available &&
      calculated.wind_source == source &&
      equals(calculated.wind.bearing, wind.bearing) &&
      equals(calculated.wind.norm, wind.norm);
  }

  bool SelectsNone() noexcept {
    computer.Select(settings, basic, calculated);
    return !calculated.wind_available &&
      calculated.wind_source == Source::NONE;
  }
};

static void
TestNone() noexcept
{
  Fixture f;
  ok1(f.SelectsNone());
}

static void
TestExternalPreferred() noexcept
{
  Fixture f;
  f.SetExternal(10);
  ok1(f.Selects(Source::EXTERNAL, EXTERNAL));

  f.SetEstimated(20);
  ok1(f.Selects(Source::EXTERNAL, EXTERNAL));
}

static void
TestConnectionLost() noexcept
{
  Fixture f;
  f.SetExternal(10);
  f.SetEstimated(10);
  ok1(f.Selects(Source::EXTERNAL, EXTERNAL));

  f.basic.external_wind_available.Clear();
  ok1(f.Selects(Source::CIRCLING, ESTIMATED));

  f.SetExternal(30);
  ok1(f.Selects(Source::EXTERNAL, EXTERNAL));

  f.basic.external_wind_available.Clear();
  f.calculated.estimated_wind_available.Clear();
  ok1(f.SelectsNone());
}

static void
TestExternalDisabled() noexcept
{
  Fixture f;
  f.settings.external_wind = false;
  f.SetExternal(20);
  ok1(f.SelectsNone());

  f.SetEstimated(10);
  ok1(f.Selects(Source::CIRCLING, ESTIMATED));
}

static void
TestManual() noexcept
{
  Fixture f;
  f.SetExternal(10);
  f.SetEstimated(10);
  f.SetManual(20);
  ok1(f.Selects(Source::MANUAL, MANUAL));

  f.SetEstimated(30);
  ok1(f.Selects(Source::CIRCLING, ESTIMATED));

  f.SetExternal(30);
  ok1(f.Selects(Source::EXTERNAL, EXTERNAL));
}

int
main()
{
  plan_tests(12);

  TestNone();
  TestExternalPreferred();
  TestConnectionLost();
  TestExternalDisabled();
  TestManual();

  return exit_status();
}
