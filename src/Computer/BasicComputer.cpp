// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "BasicComputer.hpp"
#include "NMEA/MoreData.hpp"
#include "NMEA/Derived.hpp"
#include "Settings.hpp"
#include "Engine/GlideSolvers/GlidePolar.hpp"
#include "Atmosphere/AirDensity.hpp"
#include "Geo/Gravity.hpp"
#include "Math/LowPassFilter.hpp"
#include "Math/Util.hpp"
#include "time/Cast.hxx"

#include <algorithm>
#include <cmath>

static constexpr double INVERSE_G = 1. / GRAVITY;
static constexpr double INVERSE_2G = INVERSE_G / 2.;

/**
 * Fill vario values when they are provided by the external vario.
 * This is a short path that works even when no GPS (providing GPS
 * time) is connected.
 */
static void
FillVario(MoreData &data) noexcept
{
  if (data.total_energy_vario_available) {
    data.brutto_vario = data.total_energy_vario;
    data.brutto_vario_available = data.total_energy_vario_available;

    if (!data.netto_vario_available)
      /* copy the NettoVario value from BruttoVario; it will be
         overwritten by ComputeNettoVario() if the GliderSinkRate is
         known */
      data.netto_vario = data.brutto_vario;
  }
}

static void
ComputePressure(NMEAInfo &basic, const AtmosphericPressure qnh) noexcept
{
  const bool static_pressure_available = basic.static_pressure_available;
  const bool pressure_altitude_available = basic.pressure_altitude_available;

  /* Use the QNH reported by the device that supplied each altitude, so
     QNH values from different devices are not mixed; fall back to the
     global QNH when the source device did not report one (#3627). */
  const AtmosphericPressure baro_qnh =
    basic.baro_altitude_qnh_available && basic.baro_altitude_qnh.IsPlausible()
    ? basic.baro_altitude_qnh : qnh;
  const AtmosphericPressure ambient_qnh =
    basic.ambient_pressure_qnh_available && basic.ambient_pressure_qnh.IsPlausible()
    ? basic.ambient_pressure_qnh : qnh;

  if (!static_pressure_available) {
    if (pressure_altitude_available) {
      basic.static_pressure =
        AtmosphericPressure::PressureAltitudeToStaticPressure(basic.pressure_altitude);
      basic.static_pressure_available = basic.pressure_altitude_available;
    } else if (basic.baro_altitude_available && baro_qnh.IsPlausible()) {
      basic.static_pressure =
        baro_qnh.QNHAltitudeToStaticPressure(basic.baro_altitude);
      basic.static_pressure_available = basic.baro_altitude_available;
    }
  }

  if (!pressure_altitude_available) {
    if (static_pressure_available) {
      basic.pressure_altitude =
        AtmosphericPressure::StaticPressureToPressureAltitude(basic.static_pressure);
      basic.pressure_altitude_available = basic.static_pressure_available;
    } else if (basic.baro_altitude_available && baro_qnh.IsPlausible()) {
      basic.pressure_altitude =
        baro_qnh.QNHAltitudeToPressureAltitude(basic.baro_altitude);
      basic.pressure_altitude_available = basic.baro_altitude_available;
    }
  }

  /* Ambient values derived from baro altitude inherit its source QNH
     when plausible; otherwise the global fallback remains. */
  if (!static_pressure_available && !pressure_altitude_available &&
      basic.baro_altitude_available && baro_qnh.IsPlausible()) {
    basic.ambient_pressure_qnh_available.Clear();
    if (basic.baro_altitude_qnh_available &&
        basic.baro_altitude_qnh.IsPlausible()) {
      basic.ambient_pressure_qnh = basic.baro_altitude_qnh;
      basic.ambient_pressure_qnh_available =
        basic.baro_altitude_qnh_available;
    }
  }

  if (ambient_qnh.IsPlausible() &&
      (!basic.baro_altitude_available || basic.baro_altitude_weak)) {
    /* A strong baro altitude reported by a device already includes
       that device's QNH; keep it instead of recomputing from static
       pressure or pressure altitude with a possibly different QNH.
       Weak generic values remain replaceable by the fallback. */

    if (static_pressure_available) {
      basic.baro_altitude =
        ambient_qnh.StaticPressureToQNHAltitude(basic.static_pressure);
      basic.baro_altitude_available = basic.static_pressure_available;
    } else if (pressure_altitude_available) {
      basic.baro_altitude =
        ambient_qnh.PressureAltitudeToQNHAltitude(basic.pressure_altitude);
      basic.baro_altitude_available = basic.pressure_altitude_available;
    }
  } else if (!basic.baro_altitude_available && pressure_altitude_available)
    /* no QNH, but let's fill in the best fallback value we can get,
       without setting BaroAltitudeAvailable */
    basic.baro_altitude = basic.pressure_altitude;
}

static void
ComputeNavAltitude(MoreData &basic, const FeaturesSettings &features) noexcept
{
  basic.nav_altitude = features.nav_baro_altitude_enabled &&
    basic.baro_altitude_available
    ? basic.baro_altitude
    : basic.gps_altitude;
}

static void
ComputeTrack(NMEAInfo &basic, const NMEAInfo &last) noexcept
{
  if (basic.track_available ||
      !basic.location_available ||
      !last.location_available ||
      !basic.location_available.Modified(last.location_available))
    return;

  const GeoVector v = last.location.DistanceBearing(basic.location);
  if (v.distance >= 1) {
    basic.track = v.bearing;
    basic.track_available = basic.location_available;
  }
}

/**
 * Fallback heading calculation if no compass is connected.
 */
static void
ComputeHeading(AttitudeState &attitude, const NMEAInfo &basic,
               const DerivedInfo &calculated) noexcept
{
  if (attitude.heading_available) {
    /* compass connected, don't need to calculate it */
    return;
  }

  if (!basic.track_available) {
    /* calculation not possible; set a dummy value (heading north) to
       avoid accessing uninitialised memory */
    attitude.heading = Angle::Zero();
    return;
  }

  if (basic.ground_speed_available && calculated.wind_available &&
      (basic.ground_speed > 0 || calculated.wind.IsNonZero()) &&
      calculated.flight.flying) {
    auto x0 = basic.track.fastsine() * basic.ground_speed;
    auto y0 = basic.track.fastcosine() * basic.ground_speed;
    x0 += calculated.wind.bearing.fastsine() * calculated.wind.norm;
    y0 += calculated.wind.bearing.fastcosine() * calculated.wind.norm;

    attitude.heading = Angle::FromXY(y0, x0).AsBearing();
  } else {
    attitude.heading = basic.track;
  }
  attitude.heading_available = basic.track_available;
}

/**
 * Attempt to compute airspeed when it is not yet available from:
 * 1) dynamic pressure and air density derived from some altitude.
 * 2) pitot pressure and static pressure.
 * 3) ground speed and wind.
 */
static void
ComputeAirspeed(NMEAInfo &basic, const DerivedInfo &calculated) noexcept
{
  if (basic.airspeed_available && basic.airspeed_real)
    /* got it already */
    return;

  const auto any_altitude = basic.GetAnyAltitude();

  if (!basic.airspeed_available && any_altitude) {
    double dyn; bool available = false;
    if (basic.dyn_pressure_available) {
      dyn = basic.dyn_pressure.GetHectoPascal();
      available = true;
    } else if (basic.pitot_pressure_available && basic.static_pressure_available) {
      dyn = basic.pitot_pressure.GetHectoPascal() - basic.static_pressure.GetHectoPascal();
      // suppress speeds below ~25 km/h
      available = dyn >= MIN_DYNAMIC_PRESSURE_HPA;
    }
    if (available) {
      basic.indicated_airspeed =
        IndicatedAirspeedFromDynamicPressure(dyn);
      basic.true_airspeed = basic.indicated_airspeed *
                            AirDensityRatio(*any_altitude);

      basic.airspeed_available.Update(basic.clock);
      basic.airspeed_real = true; // Anyway not less real then any other method.
      return;
    }
  }

  if (!basic.ground_speed_available || !calculated.wind_available ||
      !calculated.flight.flying ||
      (basic.ground_speed > 0 && !basic.track_available)) {
    /* GS+wind TAS needs a track whenever ground speed is used */
    basic.airspeed_available.Clear();
    return;
  }

  double TrueAirspeedEstimated = 0;

  const SpeedVector wind = calculated.wind;
  if (basic.ground_speed > 0 || wind.IsNonZero()) {
    auto x0 = basic.track.fastsine() * basic.ground_speed;
    auto y0 = basic.track.fastcosine() * basic.ground_speed;
    x0 += wind.bearing.fastsine() * wind.norm;
    y0 += wind.bearing.fastcosine() * wind.norm;

    TrueAirspeedEstimated = hypot(x0, y0);
  }

  basic.true_airspeed = TrueAirspeedEstimated;

  basic.indicated_airspeed = TrueAirspeedEstimated;
  if (any_altitude)
    basic.indicated_airspeed /= AirDensityRatio(*any_altitude);

  basic.airspeed_available.Update(basic.clock);
  basic.airspeed_real = false;
}

/**
 * Calculates energy height on TAS basis
 *
 * \f${m/2} \times v^2 = m \times g \times h\f$ therefore \f$h = {v^2}/{2 \times g}\f$
 */
static void
ComputeEnergyHeight(MoreData &basic) noexcept
{
  if (basic.airspeed_available)
    basic.energy_height = Square(basic.true_airspeed) * INVERSE_2G;
  else
    /* setting EnergyHeight to zero is the safe approach, as we don't know the kinetic energy
       of the glider for sure. */
    basic.energy_height = 0;

  basic.TE_altitude = basic.nav_altitude + basic.energy_height;
}

/**
 * Calculates the vario values for gps vario, gps total energy vario
 * Sets Vario to GPSVario or received Vario data from instrument
 */
static void
ComputeGPSVario(MoreData &basic,
                const MoreData &last, const MoreData &last_gps) noexcept
{
  if (basic.noncomp_vario_available && last.noncomp_vario_available) {
    /* If we have a noncompensated vario signal, we use that to compute
       the "GPS" total energy vario value, even if navigate by GPS
       altitude is configured, because a vario is expected to be more
       exact. */

    /* use the "Validity" time stamp, because it reflects when this
       vertical speed was measured, and GPS time may not be available */
    const auto delta_t =
      basic.noncomp_vario_available.GetTimeDifference(last.noncomp_vario_available);

    if (delta_t.count() > 0) {
      /* only update when a new value was received */

      basic.gps_vario = basic.noncomp_vario;
      basic.gps_vario_available = basic.noncomp_vario_available;
    }
  } else if (basic.pressure_altitude_available && last.pressure_altitude_available) {
    /* Barring that, we prefer pressure altitude for the "GPS" vario,
       even if navigate by GPS altitude is configured, because pressure
       altitude is expected to be more exact. */

    const auto delta_t =
      basic.pressure_altitude_available.GetTimeDifference(last.pressure_altitude_available);

    if (delta_t.count() > 0) {
      /* only update when a new value was received */

      auto delta_h = basic.pressure_altitude - last.pressure_altitude;

      basic.gps_vario = delta_h / ToFloatSeconds(delta_t);
      basic.gps_vario_available = basic.pressure_altitude_available;
    }
  } else if (basic.baro_altitude_available && last.baro_altitude_available) {
    /* barometric altitude is also ok, but it's rare that it is
       available when pressure altitude is not */

    const auto delta_t =
      basic.baro_altitude_available.GetTimeDifference(last.baro_altitude_available);

    if (delta_t.count() > 0) {
      /* only update when a new value was received */

      auto delta_h = basic.baro_altitude - last.baro_altitude;

      basic.gps_vario = delta_h / ToFloatSeconds(delta_t);
      basic.gps_vario_available = basic.baro_altitude_available;
    }
  } else if (basic.gps_altitude_available && last_gps.gps_altitude_available &&
             basic.time_available && last_gps.time_available) {
    /* use the GPS time stamp, because it reflects when this altitude
       was measured by the GPS receiver; the Validity object just
       shows when this value was parsed by XCSoar */
    const auto delta_t = basic.time - last_gps.time;

    if (delta_t.count() > 0) {
      /* only update when a new value was received */

      auto delta_h = basic.gps_altitude - last_gps.gps_altitude;

      basic.gps_vario = delta_h / ToFloatSeconds(delta_t);
      basic.gps_vario_available = basic.gps_altitude_available;
    }
  } else {
    basic.gps_vario = 0;
    basic.gps_vario_available.Clear();
  }
}

static void
ComputeBruttoVario(MoreData &basic) noexcept
{
  if (basic.total_energy_vario_available) {
    basic.brutto_vario = basic.total_energy_vario;
    basic.brutto_vario_available = basic.total_energy_vario_available;
  } else {
    basic.brutto_vario = basic.gps_vario;
    basic.brutto_vario_available = basic.gps_vario_available;
  }
}

/**
 * Glider polar sink [m/s] for netto vario (negative when sinking).
 */
static double
GetGliderSinkRate(const MoreData &basic, const DerivedInfo &calculated,
                  const ComputerSettings &settings) noexcept
{
  if (calculated.flight.flying && basic.airspeed_available &&
      settings.polar.glide_polar_task.IsValid()) {
    const double g_load = basic.acceleration.available
      ? basic.acceleration.g_load
      : 1.;

    /* MergeThread runs before CalculationThread updates the shared
       polar; apply density ratio here so SinkRate() sees TAS at
       altitude. */
    GlidePolar polar = settings.polar.glide_polar_task;
    if (const auto altitude = basic.GetAnyAltitude())
      polar.SetDensityRatio(AirDensityRatio(*altitude));

    return -polar.SinkRate(basic.true_airspeed, g_load);
  }

  return calculated.sink_rate;
}

/**
 * Compute the NettoVario value if it's unavailable.
 */
static void
ComputeNettoVario(MoreData &basic, double sink_rate) noexcept
{
  if (basic.netto_vario_available)
    /* got it already */
    return;

  basic.netto_vario = basic.brutto_vario - sink_rate;
}

/** Ease toward a once-a-second fix.  Tau is wall time, in seconds. */
static Angle
EaseAngle(Angle shown, Angle target, double dt) noexcept
{
  constexpr double tau = 1.0;
  if (!(dt > 0))
    return shown;

  const double a = 1. - std::exp(-dt / tau);
  return Angle::Radians(LowPassFilter(shown.Radians(),
                                      target.Radians(), a));
}

/**
 * Simulator and replay have no AHRS unless the log already carries
 * one.  Pitch is the climb angle.  Bank is the coordinated-turn angle
 * from yaw rate (change of track).  Both are eased: the fix arrives
 * about once a second, and a step there makes the horizon jump.
 *
 * @param frame seconds of easing for this merge
 */
void
BasicComputer::EstimatePlaybackAttitude(MoreData &basic, const MoreData &last,
                                        const DerivedInfo &calculated,
                                        double frame) noexcept
{
  if (!basic.gps.simulator && !basic.gps.replay) {
    playback.bank = Angle::Zero();
    playback.pitch = Angle::Zero();
    playback.shown = false;
    return;
  }

  const double speed = basic.airspeed_available
    ? basic.true_airspeed
    : basic.ground_speed;
  if (!(speed > 0))
    return;

  /* Once flying with an airspeed, ComputeDynamics() estimates bank
     from the smoothed turn rate.  Until then, use the track change. */
  if (!basic.attitude.bank_angle_available &&
      !(calculated.flight.flying && basic.airspeed_available)) {
    if (calculated.flight.flying) {
      playback.yaw_rate = calculated.turn_rate_heading;
    } else if (basic.track_available && last.track_available &&
               basic.time_available && last.time_available) {
      const auto dt = basic.time - last.time;
      if (dt.count() > 0)
        playback.yaw_rate = std::clamp((basic.track - last.track).AsDelta() /
                                       ToFloatSeconds(dt),
                                       Angle::Degrees(-50),
                                       Angle::Degrees(50));
    }

    const auto target =
      Angle::Radians(atan((playback.yaw_rate * speed * INVERSE_G).Radians()));
    playback.bank = EaseAngle(playback.bank, target, frame);
    basic.attitude.bank_angle = playback.bank;
    basic.attitude.bank_angle_available = basic.track_available;
  }

  if (!basic.attitude.pitch_angle_available &&
      !basic.total_energy_vario_available &&
      basic.gps_vario_available) {
    const auto target = Angle::FromXY(speed, basic.gps_vario);
    playback.pitch = EaseAngle(playback.pitch, target, frame);
    basic.attitude.pitch_angle = playback.pitch;
    basic.attitude.pitch_angle_available = basic.gps_vario_available;
  }
}

/**
 * Calculates the estimated bank and pitch angles
 */
void
BasicComputer::ComputeDynamics(MoreData &basic, const MoreData &last,
                               const DerivedInfo &calculated,
                               double frame) noexcept
{
  EstimatePlaybackAttitude(basic, last, calculated, frame);

  if (!calculated.flight.flying)
    return;

  if (basic.ground_speed <= 0 &&
      (!calculated.wind_available || calculated.wind.IsZero()))
    return;

  if (!basic.airspeed_available)
    return;

  // estimate bank angle (assuming balanced turn)
  const auto angle = atan((calculated.turn_rate_heading
      * basic.true_airspeed * INVERSE_G).Radians());
  const bool playback_fix = basic.gps.simulator || basic.gps.replay;

  if (!basic.attitude.bank_angle_available) {
    auto target = Angle::Radians(angle);
    if (playback_fix) {
      playback.bank = EaseAngle(playback.bank, target, frame);
      target = playback.bank;
    }
    basic.attitude.bank_angle = target;
    basic.attitude.bank_angle_available = std::max(basic.attitude.heading_available,
                                                   basic.airspeed_available);
  }

  if (!basic.attitude.pitch_angle_available && basic.total_energy_vario_available) {
    // estimate pitch angle (assuming balanced turn)
    auto target = Angle::FromXY(basic.true_airspeed,
                                basic.gps_vario - basic.total_energy_vario);
    if (playback_fix) {
      playback.pitch = EaseAngle(playback.pitch, target, frame);
      target = playback.pitch;
    }
    basic.attitude.pitch_angle = target;
    basic.attitude.pitch_angle_available = std::max({
        basic.airspeed_available,
        basic.gps_vario_available,
        basic.total_energy_vario_available,
      });
  }

  if (!basic.acceleration.available)
    basic.acceleration.ProvideGLoad(1. / std::max(0.001, fabs(cos(angle))), false);
}

void
BasicComputer::Fill(MoreData &data, const AtmosphericPressure qnh,
                    const FeaturesSettings &features) noexcept
{
  FillVario(data);
  ComputePressure(data, qnh);
  ComputeNavAltitude(data, features);
}

void
BasicComputer::Fill(MoreData &data,
                    const ComputerSettings &settings_computer) noexcept
{
  const AtmosphericPressure qnh = settings_computer.pressure_available
    ? settings_computer.pressure
    : AtmosphericPressure::Zero();
  Fill(data, qnh, settings_computer.features);
}

void
BasicComputer::Compute(MoreData &data,
                       const MoreData &last, const MoreData &last_gps,
                       const DerivedInfo &calculated,
                       const ComputerSettings &settings) noexcept
{
  ComputeTrack(data, last_gps);

  ground_speed.Compute(data);

  ComputeAirspeed(data, calculated);

  ComputeHeading(data.attitude, data, calculated);

  ComputeEnergyHeight(data);
  ComputeGPSVario(data, last, last_gps);
  ComputeBruttoVario(data);
  const double sink_rate = GetGliderSinkRate(data, calculated, settings);
  ComputeNettoVario(data, sink_rate);
  filtered_vario.Compute(data, sink_rate);
  const double frame = (data.gps.simulator || data.gps.replay)
    ? PlaybackFrame()
    : 0.;
  ComputeDynamics(data, last, calculated, frame);
}

double
BasicComputer::PlaybackFrame() noexcept
{
  if (playback.frame >= 0)
    return playback.frame;

  using clock = std::chrono::steady_clock;
  const auto now = clock::now();
  double dt = 0.05;
  if (playback.shown) {
    dt = std::chrono::duration<double>(now - playback.shown_at).count();
    /* A burst of calls (a unit test, or a replay catching up) still
       has to move.  A stall must not snap the horizon across. */
    if (dt < 0.02)
      dt = 0.05;
    else if (dt > 0.5)
      dt = 0.5;
  }

  playback.shown = true;
  playback.shown_at = now;
  return dt;
}
