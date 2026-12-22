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
  plan_tests(55);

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

  /* a strong pressure altitude and QNH do not replace a strong baro */
  MoreData strong_pressure;
  strong_pressure.Reset();
  strong_pressure.clock = TimeStamp{FloatDuration{41}};
  strong_pressure.ProvideBaroAltitudeTrue(450);
  strong_pressure.ProvidePressureAltitude(400);
  computer.Fill(strong_pressure, qnh, settings.features);
  ok1(equals(strong_pressure.baro_altitude, 450));

  /* static pressure and QNH do not replace it either */
  MoreData strong_baro_static;
  strong_baro_static.Reset();
  strong_baro_static.clock = TimeStamp{FloatDuration{42}};
  strong_baro_static.ProvideBaroAltitudeTrue(450);
  strong_baro_static.ProvideStaticPressure(
    AtmosphericPressure::PressureAltitudeToStaticPressure(400));
  computer.Fill(strong_baro_static, qnh, settings.features);
  ok1(equals(strong_baro_static.baro_altitude, 450));

  /* a weak generic baro value remains replaceable by the fallback */
  MoreData weak_baro;
  weak_baro.Reset();
  weak_baro.clock = TimeStamp{FloatDuration{43}};
  weak_baro.ProvideWeakBaroAltitude(450);
  weak_baro.ProvidePressureAltitude(400);
  computer.Fill(weak_baro, qnh, settings.features);
  ok1(equals(weak_baro.baro_altitude,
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

  /* baro-derived ambient values inherit the source QNH, so a second
     Fill() does not switch to the global QNH */
  MoreData weak_baro_source;
  weak_baro_source.Reset();
  weak_baro_source.clock = TimeStamp{FloatDuration{53}};
  weak_baro_source.ProvideWeakBaroAltitude(450);
  weak_baro_source.baro_altitude_qnh = source_qnh;
  weak_baro_source.baro_altitude_qnh_available.Update(weak_baro_source.clock);
  computer.Fill(weak_baro_source, qnh, settings.features);
  ok1(weak_baro_source.ambient_pressure_qnh_available &&
      equals(weak_baro_source.ambient_pressure_qnh.GetHectoPascal(), 1020.));

  weak_baro_source.clock = TimeStamp{FloatDuration{54}};
  computer.Fill(weak_baro_source, qnh, settings.features);
  ok1(equals(weak_baro_source.baro_altitude, 450));

  /* an implausible QNH neither keeps the ambient slot nor takes it
     from a device without a usable QNH */
  NMEAInfo implausible_qnh;
  implausible_qnh.Reset();
  implausible_qnh.clock = TimeStamp{FloatDuration{55}};
  implausible_qnh.alive.Update(implausible_qnh.clock);
  implausible_qnh.ProvideStaticPressure(AtmosphericPressure::HectoPascal(902));
  implausible_qnh.settings.ProvideQNH(AtmosphericPressure::HectoPascal(1300),
                                      implausible_qnh.clock);
  ok1(implausible_qnh.settings.qnh_available &&
      !implausible_qnh.settings.qnh.IsPlausible());

  NMEAInfo valid_qnh;
  valid_qnh.Reset();
  valid_qnh.clock = TimeStamp{FloatDuration{55}};
  valid_qnh.alive.Update(valid_qnh.clock);
  valid_qnh.ProvideStaticPressure(AtmosphericPressure::HectoPascal(901));
  valid_qnh.settings.ProvideQNH(source_qnh, valid_qnh.clock);

  MoreData plausible_merge;
  plausible_merge.Reset();
  plausible_merge.Complement(implausible_qnh);
  plausible_merge.Complement(valid_qnh);
  ok1(equals(plausible_merge.static_pressure.GetHectoPascal(), 901.));
  ok1(plausible_merge.ambient_pressure_qnh_available &&
      equals(plausible_merge.ambient_pressure_qnh.GetHectoPascal(), 1020.));

  MoreData reject_implausible;
  reject_implausible.Reset();
  reject_implausible.Complement(static_noqnh);
  reject_implausible.Complement(implausible_qnh);
  ok1(equals(reject_implausible.static_pressure.GetHectoPascal(), 900.) &&
      !reject_implausible.ambient_pressure_qnh_available);

  /* an unavailable QNH flag means the value is not copied, even when
     the source storage contains a sentinel */
  NMEAInfo no_qnh_value;
  no_qnh_value.Reset();
  no_qnh_value.clock = TimeStamp{FloatDuration{56}};
  no_qnh_value.alive.Update(no_qnh_value.clock);
  no_qnh_value.settings.qnh = AtmosphericPressure::HectoPascal(999);
  no_qnh_value.ProvideStaticPressure(AtmosphericPressure::HectoPascal(900));
  no_qnh_value.ProvideBaroAltitudeTrue(450);

  MoreData copy_static;
  copy_static.Reset();
  copy_static.ambient_pressure_qnh = AtmosphericPressure::HectoPascal(1001);
  copy_static.baro_altitude_qnh = AtmosphericPressure::HectoPascal(1002);
  copy_static.Complement(no_qnh_value);
  ok1(equals(copy_static.ambient_pressure_qnh.GetHectoPascal(), 1001.) &&
      equals(copy_static.baro_altitude_qnh.GetHectoPascal(), 1002.));

  NMEAInfo no_qnh_pa;
  no_qnh_pa.Reset();
  no_qnh_pa.clock = TimeStamp{FloatDuration{56}};
  no_qnh_pa.alive.Update(no_qnh_pa.clock);
  no_qnh_pa.settings.qnh = AtmosphericPressure::HectoPascal(999);
  no_qnh_pa.ProvidePressureAltitude(400);

  MoreData copy_pa;
  copy_pa.Reset();
  copy_pa.ambient_pressure_qnh = AtmosphericPressure::HectoPascal(1001);
  copy_pa.Complement(no_qnh_pa);
  ok1(equals(copy_pa.ambient_pressure_qnh.GetHectoPascal(), 1001.));

  /* replacing the ambient source preserves usable dynamic pressure
     from the old pair, but not the old pitot value itself */
  NMEAInfo open_vario;
  open_vario.Reset();
  open_vario.clock = TimeStamp{FloatDuration{57}};
  open_vario.alive.Update(open_vario.clock);
  open_vario.ProvidePitotPressure(AtmosphericPressure::HectoPascal(902));
  open_vario.clock = TimeStamp{FloatDuration{58}};
  open_vario.ProvideStaticPressure(AtmosphericPressure::HectoPascal(900));

  NMEAInfo acd_later;
  acd_later.Reset();
  acd_later.clock = TimeStamp{FloatDuration{59}};
  acd_later.alive.Update(acd_later.clock);
  acd_later.ProvidePressureAltitude(500);
  acd_later.settings.ProvideQNH(source_qnh, acd_later.clock);

  MoreData airspeed_merge;
  airspeed_merge.Reset();
  airspeed_merge.Complement(open_vario);
  airspeed_merge.Complement(acd_later);
  ok1(airspeed_merge.dyn_pressure_available &&
      equals(airspeed_merge.dyn_pressure.GetHectoPascal(), 2.));
  ok1(airspeed_merge.dyn_pressure_available ==
      open_vario.pitot_pressure_available);
  ok1(!airspeed_merge.pitot_pressure_available);

  airspeed_merge.clock = TimeStamp{FloatDuration{60}};
  Run(computer, airspeed_merge, airspeed_merge, calculated, settings);
  ok1(airspeed_merge.airspeed_available && airspeed_merge.airspeed_real);

  /* a below-threshold difference must not mask an explicit dynamic
     pressure from the incoming device */
  NMEAInfo low_difference;
  low_difference.Reset();
  low_difference.clock = TimeStamp{FloatDuration{61}};
  low_difference.alive.Update(low_difference.clock);
  low_difference.ProvideStaticPressure(AtmosphericPressure::HectoPascal(900));
  low_difference.ProvidePitotPressure(AtmosphericPressure::HectoPascal(900.1));

  NMEAInfo explicit_dyn;
  explicit_dyn.Reset();
  explicit_dyn.clock = TimeStamp{FloatDuration{61}};
  explicit_dyn.alive.Update(explicit_dyn.clock);
  explicit_dyn.ProvidePressureAltitude(500);
  explicit_dyn.ProvideDynamicPressure(AtmosphericPressure::HectoPascal(1.5));
  explicit_dyn.settings.ProvideQNH(source_qnh, explicit_dyn.clock);

  MoreData low_merge;
  low_merge.Reset();
  low_merge.Complement(low_difference);
  low_merge.Complement(explicit_dyn);
  ok1(low_merge.dyn_pressure_available &&
      equals(low_merge.dyn_pressure.GetHectoPascal(), 1.5));

  /* the incoming preferred device's own airspeed source wins over the
     preserved differential from the replaced pair */
  MoreData preferred_dyn;
  preferred_dyn.Reset();
  preferred_dyn.Complement(open_vario);
  preferred_dyn.Complement(explicit_dyn);
  ok1(preferred_dyn.dyn_pressure_available &&
      equals(preferred_dyn.dyn_pressure.GetHectoPascal(), 1.5));

  NMEAInfo acd_pair;
  acd_pair.Reset();
  acd_pair.clock = TimeStamp{FloatDuration{62}};
  acd_pair.alive.Update(acd_pair.clock);
  acd_pair.ProvideStaticPressure(AtmosphericPressure::HectoPascal(901));
  acd_pair.ProvidePitotPressure(AtmosphericPressure::HectoPascal(905));
  acd_pair.ProvidePressureAltitude(500);
  acd_pair.settings.ProvideQNH(source_qnh, acd_pair.clock);

  MoreData preferred_pair;
  preferred_pair.Reset();
  preferred_pair.Complement(open_vario);
  preferred_pair.Complement(acd_pair);
  ok1(!preferred_pair.dyn_pressure_available &&
      equals(preferred_pair.static_pressure.GetHectoPascal(), 901.) &&
      equals(preferred_pair.pitot_pressure.GetHectoPascal(), 905.));

  /* an implausible device QNH is not recorded as the datum when the
     global QNH was used for the derivation */
  MoreData implausible_baro_source;
  implausible_baro_source.Reset();
  implausible_baro_source.clock = TimeStamp{FloatDuration{63}};
  implausible_baro_source.ProvideWeakBaroAltitude(450);
  implausible_baro_source.baro_altitude_qnh =
    AtmosphericPressure::HectoPascal(1300);
  implausible_baro_source.baro_altitude_qnh_available.Update(
    implausible_baro_source.clock);
  computer.Fill(implausible_baro_source, qnh, settings.features);
  ok1(!implausible_baro_source.ambient_pressure_qnh_available &&
      equals(implausible_baro_source.static_pressure.GetHectoPascal(),
             qnh.QNHAltitudeToStaticPressure(450).GetHectoPascal()));

  return exit_status();
}
