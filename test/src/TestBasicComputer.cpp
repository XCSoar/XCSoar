// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Computer/BasicComputer.hpp"
#include "Computer/Settings.hpp"
#include "Atmosphere/AirDensity.hpp"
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

struct PressureCase {
  bool static_available;
  bool pressure_available;
  bool baro_available;
  bool baro_weak;
  bool pressure_weak;
  unsigned baro_qnh_state;
  unsigned ambient_qnh_state;
  unsigned global_qnh_state;
};

/* 2^5 availability/weak flags * 7 baro QNH states * 7 ambient states *
   4 global QNH states. */
constexpr unsigned PRESSURE_CASE_COUNT = 6272;

struct PressureResult {
  double static_pressure;
  double pressure_altitude;
  double baro_altitude;
  bool static_available;
  bool pressure_available;
  bool baro_available;
  bool baro_weak;
  bool pressure_weak;
  AtmosphericPressure baro_qnh;
  AtmosphericPressure ambient_qnh;
  bool baro_qnh_available;
  bool ambient_qnh_available;
};

static PressureCase
DecodePressureCase(unsigned i) noexcept
{
  PressureCase c{};
  c.static_available = (i >> 0) & 1;
  c.pressure_available = (i >> 1) & 1;
  c.baro_available = (i >> 2) & 1;
  c.baro_weak = (i >> 3) & 1;
  c.pressure_weak = (i >> 4) & 1;

  i >>= 5;
  c.baro_qnh_state = i % 7;
  i /= 7;
  c.ambient_qnh_state = i % 7;
  i /= 7;
  c.global_qnh_state = i % 4;
  return c;
}

static void
SetPressureAvailability(Validity &available, bool valid,
                        TimeStamp clock) noexcept
{
  if (valid)
    available.Update(clock);
  else
    available.Clear();
}

static void
SetPressureQnh(AtmosphericPressure &value, Validity &available,
               unsigned state, double plausible_value, TimeStamp clock,
               unsigned sentinel) noexcept
{
  switch (state) {
  case 0:
    value = AtmosphericPressure::HectoPascal(700 + sentinel);
    available.Clear();
    break;
  case 1:
    value = AtmosphericPressure::HectoPascal(plausible_value);
    available.Update(clock);
    break;
  case 2:
    value = AtmosphericPressure::HectoPascal(1300 + 100 * sentinel);
    available.Update(clock);
    break;
  case 3:
    value = AtmosphericPressure::HectoPascal(100);
    available.Update(clock);
    break;
  case 4:
    value = AtmosphericPressure::HectoPascal(100.01);
    available.Update(clock);
    break;
  case 5:
    value = AtmosphericPressure::HectoPascal(1199.99);
    available.Update(clock);
    break;
  default:
    value = AtmosphericPressure::HectoPascal(1200);
    available.Update(clock);
    break;
  }
}

static MoreData
MakePressureInput(const PressureCase &c, unsigned sentinel) noexcept
{
  MoreData data;
  data.Reset();
  const auto clock = TimeStamp{FloatDuration{100}};
  data.clock = clock;

  data.static_pressure = AtmosphericPressure::HectoPascal(
    c.static_available ? 900 : 800 + sentinel);
  SetPressureAvailability(data.static_pressure_available,
                          c.static_available, clock);
  data.pressure_altitude = c.pressure_available ? 400 : 700 + sentinel;
  SetPressureAvailability(data.pressure_altitude_available,
                          c.pressure_available, clock);
  data.pressure_altitude_weak = c.pressure_weak;
  data.baro_altitude = c.baro_available ? 450 : 750 + sentinel;
  SetPressureAvailability(data.baro_altitude_available,
                          c.baro_available, clock);
  data.baro_altitude_weak = c.baro_weak;

  SetPressureQnh(data.baro_altitude_qnh, data.baro_altitude_qnh_available,
                 c.baro_qnh_state, 1020, clock, sentinel);
  SetPressureQnh(data.ambient_pressure_qnh,
                 data.ambient_pressure_qnh_available,
                 c.ambient_qnh_state, 1015, clock, sentinel);
  return data;
}

static PressureResult
CapturePressure(const MoreData &data) noexcept
{
  PressureResult r;
  r.static_pressure = data.static_pressure.GetHectoPascal();
  r.pressure_altitude = data.pressure_altitude;
  r.baro_altitude = data.baro_altitude;
  r.static_available = data.static_pressure_available;
  r.pressure_available = data.pressure_altitude_available;
  r.baro_available = data.baro_altitude_available;
  r.baro_weak = data.baro_altitude_weak;
  r.pressure_weak = data.pressure_altitude_weak;
  r.baro_qnh = data.baro_altitude_qnh;
  r.ambient_qnh = data.ambient_pressure_qnh;
  r.baro_qnh_available = data.baro_altitude_qnh_available;
  r.ambient_qnh_available = data.ambient_pressure_qnh_available;
  return r;
}

static AtmosphericPressure
GlobalPressureQnh(const PressureCase &c) noexcept
{
  switch (c.global_qnh_state) {
  case 0:
    return AtmosphericPressure::Zero();
  case 1:
    return AtmosphericPressure::HectoPascal(1003);
  case 2:
    return AtmosphericPressure::HectoPascal(100);
  default:
    return AtmosphericPressure::HectoPascal(1200);
  }
}

static PressureResult
RunPressureFill(MoreData &data, AtmosphericPressure qnh) noexcept
{
  BasicComputer computer;
  ComputerSettings settings{};
  computer.Fill(data, qnh, settings.features);
  return CapturePressure(data);
}

static bool
SamePressureResult(const PressureResult &a, const PressureResult &b)
{
  if (a.static_available != b.static_available ||
      a.pressure_available != b.pressure_available ||
      a.baro_available != b.baro_available ||
      a.baro_weak != b.baro_weak ||
      a.pressure_weak != b.pressure_weak ||
      a.baro_qnh_available != b.baro_qnh_available ||
      a.ambient_qnh_available != b.ambient_qnh_available)
    return false;

  if (a.static_available &&
      !equals(a.static_pressure, b.static_pressure))
    return false;
  if (a.pressure_available &&
      !equals(a.pressure_altitude, b.pressure_altitude))
    return false;
  if (a.baro_available && !equals(a.baro_altitude, b.baro_altitude))
    return false;
  if (a.baro_qnh_available && b.baro_qnh_available &&
      (a.baro_qnh.IsPlausible() != b.baro_qnh.IsPlausible()))
    return false;
  if (a.baro_qnh_available && a.baro_qnh.IsPlausible() &&
      !equals(a.baro_qnh.GetHectoPascal(), b.baro_qnh.GetHectoPascal()))
    return false;
  if (a.ambient_qnh_available && b.ambient_qnh_available &&
      (a.ambient_qnh.IsPlausible() != b.ambient_qnh.IsPlausible()))
    return false;
  if (a.ambient_qnh_available && a.ambient_qnh.IsPlausible() &&
      !equals(a.ambient_qnh.GetHectoPascal(),
              b.ambient_qnh.GetHectoPascal()))
    return false;
  return true;
}

static bool
SamePressureValues(const PressureResult &a, const PressureResult &b)
{
  if (a.static_available != b.static_available ||
      a.pressure_available != b.pressure_available ||
      a.baro_available != b.baro_available)
    return false;
  if (a.static_available &&
      !equals(a.static_pressure, b.static_pressure))
    return false;
  if (a.pressure_available &&
      !equals(a.pressure_altitude, b.pressure_altitude))
    return false;
  return !a.baro_available ||
    equals(a.baro_altitude, b.baro_altitude);
}

/* The no-QNH fallback intentionally writes a baro value while its
   availability is false.  Check that value against the reference, but not
   against sentinel inputs, whose unavailable values may legitimately
   differ. */
static bool
SameUnavailableBaroValue(const PressureResult &a,
                         const PressureResult &b)
{
  return a.baro_available || b.baro_available ||
    equals(a.baro_altitude, b.baro_altitude);
}

/* Independent single-pass model: every input is a fresh sensor sample,
   not the output of an earlier Fill() call. */
static PressureResult
ReferencePressureFill(PressureResult x, AtmosphericPressure global) noexcept
{
  const bool static_entry = x.static_available;
  const bool pressure_entry = x.pressure_available;
  const bool baro_device_qnh =
    x.baro_qnh_available && x.baro_qnh.IsPlausible();
  const bool ambient_device_qnh =
    x.ambient_qnh_available && x.ambient_qnh.IsPlausible();
  const AtmosphericPressure baro_qnh =
    baro_device_qnh ? x.baro_qnh : global;
  const AtmosphericPressure ambient_qnh =
    ambient_device_qnh ? x.ambient_qnh : global;

  if (!static_entry) {
    if (pressure_entry) {
      x.static_pressure =
        AtmosphericPressure::PressureAltitudeToStaticPressure(
          x.pressure_altitude).GetHectoPascal();
      x.static_available = x.pressure_available;
    } else if (x.baro_available && baro_qnh.IsPlausible()) {
      x.static_pressure =
        baro_qnh.QNHAltitudeToStaticPressure(x.baro_altitude)
        .GetHectoPascal();
      x.static_available = x.baro_available;
    }
  }

  if (!pressure_entry) {
    if (static_entry) {
      x.pressure_altitude =
        AtmosphericPressure::StaticPressureToPressureAltitude(
          AtmosphericPressure::HectoPascal(x.static_pressure));
      x.pressure_available = x.static_available;
    } else if (x.baro_available && baro_qnh.IsPlausible()) {
      x.pressure_altitude =
        baro_qnh.QNHAltitudeToPressureAltitude(x.baro_altitude);
      x.pressure_available = x.baro_available;
    }
  }

  if (!static_entry && !pressure_entry && x.baro_available &&
      baro_qnh.IsPlausible()) {
    x.ambient_qnh = AtmosphericPressure::Zero();
    x.ambient_qnh_available = false;
    if (baro_device_qnh) {
      x.ambient_qnh = x.baro_qnh;
      x.ambient_qnh_available = x.baro_qnh_available;
    }
  }

  if (ambient_qnh.IsPlausible() &&
      (!x.baro_available || x.baro_weak)) {
    if (static_entry) {
      x.baro_altitude =
        ambient_qnh.StaticPressureToQNHAltitude(
          AtmosphericPressure::HectoPascal(x.static_pressure));
      x.baro_available = static_entry;
    } else if (pressure_entry) {
      x.baro_altitude =
        ambient_qnh.PressureAltitudeToQNHAltitude(x.pressure_altitude);
      x.baro_available = pressure_entry;
    } else {
      return x;
    }

  } else if (!x.baro_available && pressure_entry) {
    x.baro_altitude = x.pressure_altitude;
  }

  return x;
}

static void
DiagPressureCase(unsigned i, const PressureCase &c)
{
  diag("case %u: SP=%d PA=%d BA=%d BW=%d PW=%d BQ=%u AQ=%u G=%d",
       i, c.static_available, c.pressure_available, c.baro_available,
       c.baro_weak, c.pressure_weak, c.baro_qnh_state,
       c.ambient_qnh_state, c.global_qnh_state);
}

static void
DiagPressureResult(const char *label, const PressureResult &r)
{
  diag("%s SP=%.3f/%d PA=%.3f/%d BA=%.3f/%d BW=%d BQ=%.2f/%d AQ=%.2f/%d",
       label, r.static_pressure, r.static_available,
       r.pressure_altitude, r.pressure_available,
       r.baro_altitude, r.baro_available, r.baro_weak,
       r.baro_qnh.GetHectoPascal(), r.baro_qnh_available,
       r.ambient_qnh.GetHectoPascal(), r.ambient_qnh_available);
}

static void
RunPressureMatrix()
{
  unsigned value_failures = 0, provenance_failures = 0;

  /* Fill() is single-pass: every case starts with a fresh sensor sample. */
  for (unsigned i = 0; i < PRESSURE_CASE_COUNT; ++i) {
    const auto c = DecodePressureCase(i);
    const auto global = GlobalPressureQnh(c);

    auto first = MakePressureInput(c, 0);
    const auto raw = CapturePressure(first);
    const auto actual = RunPressureFill(first, global);
    const auto expected = ReferencePressureFill(raw, global);
    auto sentinel = MakePressureInput(c, 1);
    const auto sentinel_result = RunPressureFill(sentinel, global);
    const bool values_ok =
      SamePressureValues(actual, expected) &&
      SameUnavailableBaroValue(actual, expected) &&
      SamePressureValues(actual, sentinel_result);
    if (!values_ok) {
      ++value_failures;
      if (value_failures <= 12) {
        DiagPressureCase(i, c);
        DiagPressureResult("actual  ", actual);
        DiagPressureResult("expected", expected);
      }
    }
    ok1(values_ok);

    const bool provenance_ok =
      SamePressureResult(actual, expected) &&
      SamePressureResult(actual, sentinel_result);
    if (!provenance_ok) {
      ++provenance_failures;
      if (provenance_failures <= 12) {
        DiagPressureCase(i, c);
        DiagPressureResult("actual  ", actual);
        DiagPressureResult("expected", expected);
        DiagPressureResult("sentinel", sentinel_result);
      }
    }
    ok1(provenance_ok);
  }

  diag("pressure matrix failures: values=%u provenance=%u",
       value_failures, provenance_failures);
}

int
main()
{
  plan_tests(55 + PRESSURE_CASE_COUNT * 2 + 10 /* QNE/pitot */);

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

  /* a fresh weak baro sample inherits its source QNH and remains weak */
  MoreData weak_baro_source;
  weak_baro_source.Reset();
  weak_baro_source.clock = TimeStamp{FloatDuration{53}};
  weak_baro_source.ProvideWeakBaroAltitude(450);
  weak_baro_source.baro_altitude_qnh = source_qnh;
  weak_baro_source.baro_altitude_qnh_available.Update(weak_baro_source.clock);
  computer.Fill(weak_baro_source, qnh, settings.features);
  ok1(weak_baro_source.ambient_pressure_qnh_available &&
      equals(weak_baro_source.ambient_pressure_qnh.GetHectoPascal(), 1020.));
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

  /* QNE can provide the static side of a pitot pair when an ambient
     source with its own QNH replaces it */
  NMEAInfo qne_pair;
  qne_pair.Reset();
  qne_pair.clock = TimeStamp{FloatDuration{64}};
  qne_pair.alive.Update(qne_pair.clock);
  const auto qne_static =
    AtmosphericPressure::PressureAltitudeToStaticPressure(400);
  qne_pair.ProvidePitotPressure(AtmosphericPressure::HectoPascal(
    qne_static.GetHectoPascal() + 2));
  qne_pair.clock = TimeStamp{FloatDuration{65}};
  qne_pair.ProvidePressureAltitude(400);

  NMEAInfo qne_replacement;
  qne_replacement.Reset();
  qne_replacement.clock = TimeStamp{FloatDuration{66}};
  qne_replacement.alive.Update(qne_replacement.clock);
  qne_replacement.ProvidePressureAltitude(500);
  qne_replacement.settings.ProvideQNH(source_qnh, qne_replacement.clock);

  MoreData qne_airspeed_merge;
  qne_airspeed_merge.Reset();
  qne_airspeed_merge.Complement(qne_pair);
  qne_airspeed_merge.Complement(qne_replacement);
  ok1(qne_airspeed_merge.dyn_pressure_available &&
      equals(qne_airspeed_merge.dyn_pressure.GetHectoPascal(), 2.));
  ok1(qne_airspeed_merge.dyn_pressure_available ==
      qne_pair.pitot_pressure_available);
  ok1(!qne_airspeed_merge.pitot_pressure_available);
  ok1(equals(qne_airspeed_merge.pressure_altitude, 500));

  qne_airspeed_merge.clock = TimeStamp{FloatDuration{67}};
  Run(computer, qne_airspeed_merge, qne_airspeed_merge, calculated,
      settings);
  ok1(qne_airspeed_merge.airspeed_available &&
      qne_airspeed_merge.airspeed_real);

  /* an incoming QNE/pitot pair is an airspeed source too, so it must
     not inherit the replaced pair's differential */
  NMEAInfo incoming_qne_pair;
  incoming_qne_pair.Reset();
  incoming_qne_pair.clock = TimeStamp{FloatDuration{68}};
  incoming_qne_pair.alive.Update(incoming_qne_pair.clock);
  incoming_qne_pair.ProvidePressureAltitude(500);
  const auto incoming_qne_static =
    AtmosphericPressure::PressureAltitudeToStaticPressure(500);
  incoming_qne_pair.clock = TimeStamp{FloatDuration{69}};
  incoming_qne_pair.ProvidePitotPressure(AtmosphericPressure::HectoPascal(
    incoming_qne_static.GetHectoPascal() + 4));
  incoming_qne_pair.settings.ProvideQNH(source_qnh,
                                        incoming_qne_pair.clock);

  MoreData incoming_qne_merge;
  incoming_qne_merge.Reset();
  incoming_qne_merge.Complement(open_vario);
  incoming_qne_merge.Complement(incoming_qne_pair);
  ok1(!incoming_qne_merge.dyn_pressure_available);
  ok1(incoming_qne_merge.pitot_pressure_available &&
      equals(incoming_qne_merge.pressure_altitude, 500));

  computer.Fill(incoming_qne_merge, qnh, settings.features);
  ok1(incoming_qne_merge.static_pressure_available &&
      equals(incoming_qne_merge.static_pressure.GetHectoPascal(),
             incoming_qne_static.GetHectoPascal()));
  incoming_qne_merge.clock = TimeStamp{FloatDuration{70}};
  Run(computer, incoming_qne_merge, incoming_qne_merge, calculated,
      settings);
  ok1(incoming_qne_merge.airspeed_available &&
      incoming_qne_merge.airspeed_real);
  ok1(equals(incoming_qne_merge.indicated_airspeed,
             IndicatedAirspeedFromDynamicPressure(4)));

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

  RunPressureMatrix();

  return exit_status();
}
