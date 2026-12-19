// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Computer/BasicComputer.hpp"
#include "Computer/Settings.hpp"
#include "Atmosphere/Pressure.hpp"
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

int
main()
{
  plan_tests(32);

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

  /* #3627: the QNH must not be applied to a "weak" pressure altitude
     (e.g. FLARM $PGRMZ) when a "strong" baro altitude (e.g. ClearNav
     !w) is available */
  const AtmosphericPressure qnh = AtmosphericPressure::HectoPascal(1003);

  MoreData strong_baro;
  strong_baro.Reset();
  strong_baro.clock = TimeStamp{FloatDuration{40}};
  strong_baro.ProvideBaroAltitudeTrue(450);
  strong_baro.ProvideWeakPressureAltitude(400);
  computer.Fill(strong_baro, qnh, settings.features);
  ok1(strong_baro.baro_altitude_available);
  ok1(equals(strong_baro.baro_altitude, 450));

  /* a "strong" pressure altitude still replaces the baro altitude */
  MoreData strong_pressure;
  strong_pressure.Reset();
  strong_pressure.clock = TimeStamp{FloatDuration{41}};
  strong_pressure.ProvideBaroAltitudeTrue(450);
  strong_pressure.ProvidePressureAltitude(400);
  computer.Fill(strong_pressure, qnh, settings.features);
  ok1(equals(strong_pressure.baro_altitude,
             qnh.PressureAltitudeToQNHAltitude(400)));

  /* a device-provided static pressure is "strong" and still replaces
     the baro altitude */
  MoreData strong_static;
  strong_static.Reset();
  strong_static.clock = TimeStamp{FloatDuration{49}};
  strong_static.ProvideBaroAltitudeTrue(450);
  strong_static.ProvideStaticPressure(qnh.QNHAltitudeToStaticPressure(430));
  computer.Fill(strong_static, qnh, settings.features);
  ok1(equals(strong_static.baro_altitude, 430));

  /* a "weak" pressure altitude alone is still used as a fallback */
  MoreData weak_only;
  weak_only.Reset();
  weak_only.clock = TimeStamp{FloatDuration{42}};
  weak_only.ProvideWeakPressureAltitude(400);
  computer.Fill(weak_only, qnh, settings.features);
  ok1(weak_only.baro_altitude_available);
  ok1(equals(weak_only.baro_altitude,
             qnh.PressureAltitudeToQNHAltitude(400)));

  /* #3627: the weak guard must also cover the static-pressure path.
     The first Fill() derives a static pressure from the weak
     pressure altitude; a second Fill() on the same object must not
     apply the QNH to that derived pressure and replace the strong
     baro altitude */
  MoreData repeated;
  repeated.Reset();
  repeated.clock = TimeStamp{FloatDuration{50}};
  repeated.ProvideBaroAltitudeTrue(450);
  repeated.ProvideWeakPressureAltitude(400);
  computer.Fill(repeated, qnh, settings.features);
  ok1(repeated.static_pressure_available);
  computer.Fill(repeated, qnh, settings.features);
  ok1(equals(repeated.baro_altitude, 450));

  /* #3627: the "weak" flag must survive the device merge
     (NMEAInfo::Complement), otherwise ComputePressure() cannot tell
     the FLARM pressure altitude apart from a "strong" one */
  NMEAInfo flarm;
  flarm.Reset();
  flarm.clock = TimeStamp{FloatDuration{43}};
  flarm.alive.Update(flarm.clock);
  flarm.ProvideWeakPressureAltitude(400);

  NMEAInfo clearnav;
  clearnav.Reset();
  clearnav.clock = TimeStamp{FloatDuration{43}};
  clearnav.alive.Update(clearnav.clock);
  clearnav.ProvideBaroAltitudeTrue(450);

  MoreData merged;
  merged.Reset();
  merged.Complement(flarm);
  merged.Complement(clearnav);
  ok1(merged.pressure_altitude_weak);
  merged.clock = TimeStamp{FloatDuration{44}};
  computer.Fill(merged, qnh, settings.features);
  ok1(equals(merged.baro_altitude, 450));

  /* #3627: altitude conversions use the QNH of the device that
     supplied the altitude, not the global QNH */
  const AtmosphericPressure source_qnh = AtmosphericPressure::HectoPascal(1020);

  MoreData pa_with_qnh;
  pa_with_qnh.Reset();
  pa_with_qnh.clock = TimeStamp{FloatDuration{45}};
  pa_with_qnh.ProvidePressureAltitude(400);
  pa_with_qnh.ambient_pressure_qnh = source_qnh;
  pa_with_qnh.ambient_pressure_qnh_available.Update(pa_with_qnh.clock);
  computer.Fill(pa_with_qnh, qnh, settings.features);
  ok1(equals(pa_with_qnh.baro_altitude,
             source_qnh.PressureAltitudeToQNHAltitude(400)));

  MoreData baro_with_qnh;
  baro_with_qnh.Reset();
  baro_with_qnh.clock = TimeStamp{FloatDuration{46}};
  baro_with_qnh.ProvideBaroAltitudeTrue(450);
  baro_with_qnh.baro_altitude_qnh = source_qnh;
  baro_with_qnh.baro_altitude_qnh_available.Update(baro_with_qnh.clock);
  computer.Fill(baro_with_qnh, qnh, settings.features);
  ok1(equals(baro_with_qnh.pressure_altitude,
             source_qnh.QNHAltitudeToPressureAltitude(450)));

  /* the per-source QNH survives the device merge */
  NMEAInfo acd;
  acd.Reset();
  acd.clock = TimeStamp{FloatDuration{47}};
  acd.alive.Update(acd.clock);
  acd.ProvidePressureAltitude(400);
  acd.settings.ProvideQNH(source_qnh, acd.clock);

  MoreData merged2;
  merged2.Reset();
  merged2.Complement(acd);
  ok1(merged2.ambient_pressure_qnh_available &&
      equals(merged2.ambient_pressure_qnh.GetHectoPascal(), 1020.));

  merged2.clock = TimeStamp{FloatDuration{48}};
  computer.Fill(merged2, qnh, settings.features);
  ok1(equals(merged2.baro_altitude,
             source_qnh.PressureAltitudeToQNHAltitude(400)));

  return exit_status();
}
