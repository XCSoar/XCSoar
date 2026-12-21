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
  plan_tests(37);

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

  /* a "weak" pressure altitude alone is still used as a fallback */
  MoreData weak_only;
  weak_only.Reset();
  weak_only.clock = TimeStamp{FloatDuration{42}};
  weak_only.ProvideWeakPressureAltitude(400);
  computer.Fill(weak_only, qnh, settings.features);
  ok1(weak_only.baro_altitude_available);
  ok1(equals(weak_only.baro_altitude,
             qnh.PressureAltitudeToQNHAltitude(400)));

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

  /* #3627: the ambient slot prefers a device that brings its own QNH
     with its pressure, so the conversion stays within one device
     instead of falling back to the global QNH */
  NMEAInfo nano_like;
  nano_like.Reset();
  nano_like.clock = TimeStamp{FloatDuration{51}};
  nano_like.alive.Update(nano_like.clock);
  nano_like.ProvidePressureAltitude(400); /* no QNH reported */

  NMEAInfo cai_like;
  cai_like.Reset();
  cai_like.clock = TimeStamp{FloatDuration{51}};
  cai_like.alive.Update(cai_like.clock);
  cai_like.ProvidePressureAltitude(500);
  cai_like.settings.ProvideQNH(source_qnh, cai_like.clock);

  /* the device with both pressure and QNH wins the slot, even when
     it comes later in the list */
  MoreData merged3;
  merged3.Reset();
  merged3.Complement(nano_like);
  merged3.Complement(cai_like);
  ok1(equals(merged3.pressure_altitude, 500));
  ok1(merged3.ambient_pressure_qnh_available &&
      equals(merged3.ambient_pressure_qnh.GetHectoPascal(), 1020.));

  /* …and the conversion then uses that device's QNH, not the global */
  merged3.clock = TimeStamp{FloatDuration{52}};
  computer.Fill(merged3, qnh, settings.features);
  ok1(equals(merged3.baro_altitude,
             source_qnh.PressureAltitudeToQNHAltitude(500)));

  /* the first self-consistent device wins over a later one */
  MoreData merged4;
  merged4.Reset();
  merged4.Complement(cai_like);
  merged4.Complement(nano_like);
  ok1(equals(merged4.pressure_altitude, 500));

  /* devices without a QNH keep the old first-in-list behavior */
  NMEAInfo nano2;
  nano2.Reset();
  nano2.clock = TimeStamp{FloatDuration{51}};
  nano2.alive.Update(nano2.clock);
  nano2.ProvidePressureAltitude(450);

  MoreData merged5;
  merged5.Reset();
  merged5.Complement(nano_like);
  merged5.Complement(nano2);
  ok1(equals(merged5.pressure_altitude, 400));
  ok1(!merged5.ambient_pressure_qnh_available);

  /* replacing the slot holder drops its other pressure form, so no
     stale static pressure survives next to the new device's QNH */
  NMEAInfo static_noqnh;
  static_noqnh.Reset();
  static_noqnh.clock = TimeStamp{FloatDuration{51}};
  static_noqnh.alive.Update(static_noqnh.clock);
  static_noqnh.ProvideStaticPressure(AtmosphericPressure::HectoPascal(900));

  MoreData merged6;
  merged6.Reset();
  merged6.Complement(static_noqnh);
  merged6.Complement(cai_like);
  ok1(!merged6.static_pressure_available);
  ok1(equals(merged6.pressure_altitude, 500));

  return exit_status();
}
