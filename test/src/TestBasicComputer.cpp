// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Atmosphere/Pressure.hpp"
#include "Computer/BasicComputer.hpp"
#include "Computer/Settings.hpp"
#include "NMEA/Derived.hpp"
#include "NMEA/MoreData.hpp"
#include "TestUtil.hpp"

static MoreData
Sample(double time_s, double track_deg, double altitude,
       bool simulator) noexcept
{
  MoreData data;
  data.Reset();

  const auto time = TimeStamp{FloatDuration{time_s}};
  data.clock = time;
  data.alive.Update(data.clock);
  data.gps.simulator = simulator;
  data.gps.real = !simulator;

  data.time = time;
  data.time_available.Update(data.clock);
  data.track = Angle::Degrees(track_deg);
  data.track_available.Update(data.clock);
  data.ground_speed = 30;
  data.ground_speed_available.Update(data.clock);
  data.gps_altitude = altitude;
  data.gps_altitude_available.Update(data.clock);

  return data;
}

static void
Run(BasicComputer &computer, MoreData &data, const MoreData &last,
    const DerivedInfo &calculated, const ComputerSettings &settings) noexcept
{
  computer.Compute(data, last, last, calculated, settings);
}

/** Merge repeats the same fix; each pass eases the horizon. */
static MoreData
Settle(BasicComputer &computer, const MoreData &sample,
       const MoreData &last, const DerivedInfo &calculated,
       const ComputerSettings &settings) noexcept
{
  MoreData data = sample;
  for (int i = 0; i < 250; ++i) {
    data = sample;
    Run(computer, data, last, calculated, settings);
  }
  return data;
}

static MoreData
AltitudeSample(bool baro_available, bool gps_available) noexcept
{
  MoreData data;
  data.Reset();

  data.clock = TimeStamp{FloatDuration{10}};
  data.baro_altitude = 1000;
  data.gps_altitude = 2000;
  if (baro_available)
    data.baro_altitude_available.Update(data.clock);
  if (gps_available)
    data.gps_altitude_available.Update(data.clock);

  return data;
}

int
main()
{
  plan_tests(38);

  BasicComputer computer;
  /* One merge of the 15° roll must be the 50 ms ease step. */
  computer.SetPlaybackFrame(0.05);
  DerivedInfo calculated;
  calculated.flight.flying = false;
  calculated.wind_available.Clear();
  calculated.turn_rate_heading = Angle::Zero();
  calculated.sink_rate = 0;
  ComputerSettings settings{};

  auto prime = Sample(10, 0, 1000, true);
  Run(computer, prime, prime, calculated, settings);

  auto level = Sample(11, 0, 1000, true);
  Run(computer, level, prime, calculated, settings);
  ok1(level.attitude.heading_available);
  ok1(equals(level.attitude.heading, 0));
  ok1(level.attitude.bank_angle_available);
  ok1(level.attitude.pitch_angle_available);
  ok1(equals(level.attitude.bank_angle, 0));
  ok1(equals(level.attitude.pitch_angle, 0));

  /* 5° of track in one second at 30 m/s: about 15° of bank.
     One merge only starts the roll; the horizon eases onto it. */
  auto turning_once = Sample(12, 5, 1000, true);
  Run(computer, turning_once, level, calculated, settings);
  ok1(between(turning_once.attitude.bank_angle.Degrees(), 0.3, 3.0));
  ok1(equals(turning_once.attitude.pitch_angle, 0));

  const auto turning_sample = Sample(12, 5, 1000, true);
  const auto turning = Settle(computer, turning_sample, level,
                              calculated, settings);
  ok1(between(turning.attitude.bank_angle.Degrees(), 14.8, 15.1));

  /* Same fix again: merge is faster than the simulator tick. */
  auto held = Sample(12, 5, 1000, true);
  Run(computer, held, level, calculated, settings);
  ok1(between(held.attitude.bank_angle.Degrees(), 14.8, 15.1));

  /* +3 m in one second, track steady: pitch up, bank back to level. */
  const auto climbing = Settle(computer, Sample(13, 5, 1003, true),
                               turning_sample, calculated, settings);
  ok1(between(climbing.attitude.pitch_angle.Degrees(), 5.6, 5.9));
  ok1(equals(climbing.attitude.bank_angle, 0));

  auto real = Sample(14, 10, 1010, false);
  const auto before = Sample(13, 5, 1003, false);
  Run(computer, real, before, calculated, settings);
  ok1(!real.attitude.bank_angle_available);
  ok1(!real.attitude.pitch_angle_available);

  /* IGC replay: same track change, no simulator flag. */
  BasicComputer replay_computer;
  replay_computer.SetPlaybackFrame(0.05);
  auto replay_before = Sample(20, 0, 1000, false);
  replay_before.gps.replay = true;
  replay_before.gps.real = false;
  auto replay_turn = Sample(21, 5, 1000, false);
  replay_turn.gps.replay = true;
  replay_turn.gps.real = false;
  const auto replay_settled = Settle(replay_computer, replay_turn,
                                     replay_before, calculated, settings);
  ok1(between(replay_settled.attitude.bank_angle.Degrees(), 14.8, 15.1));
  ok1(equals(replay_settled.attitude.pitch_angle, 0));

  /* A log that already has attitude keeps it. */
  auto sensed = Sample(30, 0, 1000, false);
  sensed.gps.replay = true;
  sensed.gps.real = false;
  sensed.attitude.bank_angle = Angle::Degrees(7);
  sensed.attitude.bank_angle_available.Update(sensed.clock);
  sensed.attitude.pitch_angle = Angle::Degrees(-3);
  sensed.attitude.pitch_angle_available.Update(sensed.clock);
  auto sensed_next = sensed;
  sensed_next.time = TimeStamp{FloatDuration{31}};
  sensed_next.clock = sensed_next.time;
  sensed_next.track = Angle::Degrees(20);
  Run(replay_computer, sensed_next, sensed, calculated, settings);
  ok1(equals(sensed_next.attitude.bank_angle, 7));
  ok1(equals(sensed_next.attitude.pitch_angle, -3));

  /* NavAltitude: NavAltitudeAvailable() must mirror the source that
     was actually selected, not just "any source is available". */
  {
    BasicComputer fill_computer;
    FeaturesSettings features{};
    const auto no_qnh = AtmosphericPressure::Zero();

    /* baro navigation enabled: baro wins whenever it is available */
    features.nav_baro_altitude_enabled = true;

    auto both = AltitudeSample(true, true);
    fill_computer.Fill(both, no_qnh, features);
    ok1(equals(both.nav_altitude, 1000));
    ok1(both.NavAltitudeAvailable());

    auto baro_only = AltitudeSample(true, false);
    fill_computer.Fill(baro_only, no_qnh, features);
    ok1(equals(baro_only.nav_altitude, 1000));
    ok1(baro_only.NavAltitudeAvailable());

    auto gps_only = AltitudeSample(false, true);
    fill_computer.Fill(gps_only, no_qnh, features);
    ok1(equals(gps_only.nav_altitude, 2000));
    ok1(gps_only.NavAltitudeAvailable());

    auto none = AltitudeSample(false, false);
    fill_computer.Fill(none, no_qnh, features);
    ok1(!none.NavAltitudeAvailable());

    /* baro navigation disabled: GPS wins; a baro-only fix must not
       make a stale GPS altitude look available (#3655) */
    features.nav_baro_altitude_enabled = false;

    auto gps_wins = AltitudeSample(true, true);
    fill_computer.Fill(gps_wins, no_qnh, features);
    ok1(equals(gps_wins.nav_altitude, 2000));
    ok1(gps_wins.NavAltitudeAvailable());

    auto stale_gps = AltitudeSample(true, false);
    fill_computer.Fill(stale_gps, no_qnh, features);
    ok1(equals(stale_gps.nav_altitude, 2000));
    ok1(!stale_gps.NavAltitudeAvailable());

    auto gps_again = AltitudeSample(false, true);
    fill_computer.Fill(gps_again, no_qnh, features);
    ok1(equals(gps_again.nav_altitude, 2000));
    ok1(gps_again.NavAltitudeAvailable());

    auto none_again = AltitudeSample(false, false);
    fill_computer.Fill(none_again, no_qnh, features);
    ok1(!none_again.NavAltitudeAvailable());
  }

  /* #3655 on a reused object: a source expires between cycles while
     the other one keeps arriving, like a real device does. */
  {
    BasicComputer fill_computer;
    FeaturesSettings features{};
    const auto no_qnh = AtmosphericPressure::Zero();

    /* nav by GPS: the GPS altitude expires, the baro sentence still
       arrives, so its validity is refreshed */
    features.nav_baro_altitude_enabled = false;

    auto reused = AltitudeSample(true, true);
    fill_computer.Fill(reused, no_qnh, features);
    ok1(equals(reused.nav_altitude, 2000));
    ok1(reused.NavAltitudeAvailable());

    reused.clock += FloatDuration{31};
    reused.Expire();
    reused.baro_altitude_available.Update(reused.clock);
    fill_computer.Fill(reused, no_qnh, features);
    ok1(!reused.NavAltitudeAvailable());

    /* nav by baro: the baro altitude expires and the fallback to the
       still-arriving GPS altitude keeps the altitude available */
    features.nav_baro_altitude_enabled = true;

    auto fallback = AltitudeSample(true, true);
    fill_computer.Fill(fallback, no_qnh, features);
    ok1(equals(fallback.nav_altitude, 1000));

    fallback.clock += FloatDuration{31};
    fallback.Expire();
    fallback.gps_altitude_available.Update(fallback.clock);
    fill_computer.Fill(fallback, no_qnh, features);
    ok1(equals(fallback.nav_altitude, 2000));
    ok1(fallback.NavAltitudeAvailable());
  }

  return exit_status();
}
