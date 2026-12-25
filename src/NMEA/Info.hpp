// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "GPSState.hpp"
#include "time/Validity.hpp"
#include "NMEA/ExternalSettings.hpp"
#include "NMEA/Acceleration.hpp"
#include "NMEA/Gyroscope.hpp"
#include "NMEA/Attitude.hpp"
#include "SwitchState.hpp"
#include "time/BrokenDateTime.hpp"
#include "time/Stamp.hpp"
#include "Geo/GeoPoint.hpp"
#include "Atmosphere/Pressure.hpp"
#include "Atmosphere/Temperature.hpp"
#include "DeviceInfo.hpp"
#include "EngineState.hpp"
#include "FLARM/Data.hpp"
#include "Geo/SpeedVector.hpp"

#ifdef ANDROID
#include "GliderLink/GliderLinkData.hpp"
#endif

#include <optional>
#include <type_traits>

/**
 * A struct that holds all the parsed data read from the connected devices
 */
struct NMEAInfo {
  /**
   * A monotonic wall clock time, in seconds, with an undefined
   * reference.  This may get updated even if the device doesn't send
   * any data.  It is used to update and check the #Validity
   * attributes in this struct.
   */
  TimeStamp clock;

  /**
   * Is the device alive?  This attribute gets updated each time a
   * NMEA line was successfully parsed.
   */
  Validity alive;

  /**
   * The state of the GPS module.  Most of this attribute is only
   * meaningful when #location_available is set.
   */
  GPSState gps;

  AccelerationState acceleration;
  GyroscopeState gyroscope;

  AttitudeState attitude;

  Validity location_available;

  /** location of aircraft */
  GeoPoint location;

  Validity track_available;

  /** track angle in degrees true */
  Angle track;

  //############
  //   Speeds
  //############

  /**
   * Did #TrueAirspeed and/or #IndicatedAirspeed come from an
   * instrument?  If false, then it was calculated (from ground speed
   * and wind).
   */
  bool airspeed_real;

  Validity ground_speed_available;

  /**
   * Is air speed information available?
   * If not, will be estimated from ground speed and wind estimate
   * @see TrueAirspeed in Aircraft
   */
  Validity airspeed_available;

  /**
   * Speed over ground in m/s
   * @see TrueAirspeed
   * @see IndicatedAirspeed
   */
  double ground_speed;

  /**
   * True air speed (m/s)
   * @see Speed
   * @see IndicatedAirspeed
   */
  double true_airspeed;

  /**
   * Indicated air speed (m/s)
   * @see Speed
   * @see TrueAirspeed
   * @see AirDensityRatio
   */
  double indicated_airspeed;

  //##############
  //   Altitude
  //##############

  Validity gps_altitude_available;

  /** GPS altitude AMSL (m) */
  double gps_altitude;

  Validity gps_ellipsoid_altitude_available;

  /** GPS altitude above WGS84 ellipsoid (m) */
  double gps_ellipsoid_altitude;

  /**
   * Static pressure value [Pa].
   */
  AtmosphericPressure static_pressure;
  Validity static_pressure_available;

  /**
   * Pitot pressure value [Pa].
   */
  AtmosphericPressure pitot_pressure;
  Validity pitot_pressure_available;

  /**
   * Dynamic pressure value = pitot_pressure - static_pressure [Pa].
   * Use only to compute indicated airspeed.
   */
  AtmosphericPressure dyn_pressure;
  Validity dyn_pressure_available;

  /**
   * Generic sensor calibration data for linear sensors.
   * Used by some sensors e.g.:
   *   1) pitot pressure offset relative to static_pressure [hPa].
   *   2) outside air temperature sensor
   *   3) battery voltage measurement
   */
  double sensor_calibration_offset;
  double sensor_calibration_factor; // 0 is not a valid factor.
  Validity sensor_calibration_available;

  /**
   * Is a barometric altitude available?
   * @see BaroAltitude
   */
  Validity baro_altitude_available;

  /**
   * Barometric altitude on the QNH datum (m), if available.  The value
   * may be reported by a device (already corrected with that device's
   * QNH) or computed by ComputePressure() from static pressure or
   * pressure altitude. For device-reported values, baro_altitude_qnh
   * records the supplying device's QNH; derived output does not update it.
   */
  double baro_altitude;

  /**
   * Pressure altitude above the 1013.25 hPa datum (QNE, m), if available.
   * Usually reported directly by a device; ComputePressure() can also
   * derive it from static_pressure or from baro_altitude (using
   * baro_altitude_qnh).  See pressure_altitude_weak for the source
   * strength of the value.
   */
  double pressure_altitude;
  Validity pressure_altitude_available;

  /**
   * The QNH reported by the device that supplied the ambient pressure
   * (static_pressure / pressure_altitude), if any.  Used to convert
   * between pressure altitude and baro altitude without mixing QNH
   * values from different devices (#3627).
   */
  AtmosphericPressure ambient_pressure_qnh;
  Validity ambient_pressure_qnh_available;

  /**
   * The QNH reported by the device that supplied a device-reported baro
   * altitude. ComputePressure() does not maintain it for derived output.
   */
  AtmosphericPressure baro_altitude_qnh;
  Validity baro_altitude_qnh_available;

  /**
   * IGC pressure altitude above 1013.25 hPa - the pressure altitude
   * value that the device uses for IGC recording (if available).  This
   * may differ from the live pressure altitude.  Used for IGC file
   * generation to match device records.
   */
  double igc_pressure_altitude;
  Validity igc_pressure_altitude_available;

  /**
   * True when the barometric altitude came from a "weak" source: the
   * generic $PGRMZ sentence parsed without a detected FLARM
   * (NMEAParser::RMZ).  Within one device a weak value never overwrites
   * a strong one (ProvideWeakBaroAltitude); the flag is propagated by
   * Complement() across the device merge, and ComputePressure() may
   * replace it with a value computed from static pressure or pressure
   * altitude and QNH (#3627). ComputePressure() reads but does not
   * reclassify this flag; it is only meaningful on freshly merged input.
   */
  bool baro_altitude_weak;

  /**
   * True when the pressure altitude came from a "weak" source: the
   * generic $PGRMZ sentence parsed with a detected FLARM
   * (NMEAParser::RMZ).  Within one device a weak value never overwrites
   * a strong one (ProvideWeakPressureAltitude); the flag is propagated
   * by Complement() across the device merge. ComputePressure() keeps a
   * strong baro_altitude instead of replacing it with the QNH applied
   * to any pressure altitude, weak or strong (#3627).
   */
  bool pressure_altitude_weak;

  //##########
  //   Time
  //##########

  /**
   * Did the device provide a time value?
   */
  Validity time_available;

  /**
   * Global time (seconds after UTC midnight)
   */
  TimeStamp time;

  /**
   * GPS date and time (UTC).
   *
   * Check BrokenDateTime::IsDatePlausible() before using the date
   * part.
   */
  BrokenDateTime date_time_utc;

  //###########
  //   Vario
  //###########

  /**
   * Is an external gross, non-compensated, vertical speed vario signal present?
   * @see NoncompVario
   */
  Validity noncomp_vario_available;

  /**
   * Is an external total energy vario signal available?
   * @see TotalEnergyVario
   */
  Validity total_energy_vario_available;

  /**
   * Is an external netto vario signal available?
   * @see NettoVario
   */
  Validity netto_vario_available;

  /**
   * Gross, non-compensated aircraft vertical speed (m/s, up positive)
   * @see NoncompVarioAvailable
   */
  double noncomp_vario;

  /**
   * Rate of change of total energy of aircraft (m/s, up positive)
   * @see TotalEnergyVarioAvailable
   */
  double total_energy_vario;

  /**
   * Vertical speed of air mass (m/s, up positive)
   * @see NettoVarioAvailable
   */
  double netto_vario;

  //##############
  //   Settings
  //##############

  /**
   * Settings received from external devices.
   */
  ExternalSettings settings;

  //################
  //   Atmosphere
  //################

  /**
   * Is external average wind information available?
   * @see ExternalWindSpeed
   * @see ExternalWindDirection
   */
  Validity external_wind_available;

  /**
   * The average wind read from the device.  If ExternalWindAvailable
   * is false, then this value is undefined.
   */
  SpeedVector external_wind;

  /**
   * Is external instantaneous wind information available?
   */
  Validity external_instantaneous_wind_available;

  /**
   * The instantaneous wind read from the device.  If
   * ExternalInstantaneousWindAvailable is false, then this value is
   * undefined.
   */
  SpeedVector external_instantaneous_wind;

  /**
   * Is temperature information available?
   * @see OutsideAirTemperature
   */
  Validity temperature_available;
  /**
   * Temperature of outside air (if available)
   * @see TemperatureAvailable
   */
  Temperature temperature;

 /**
   * Is Magnetic Variation information available?
   */
  Validity variation_available;

  /**
   * Magnetic Variation (if available)
   */
  Angle variation;

  /**
   * Is humidity information available?
   * @see RelativeHumidity
   */
  Validity humidity_available;
  /**
   * Humidity of outside air (if available)
   * @see HumidityAvailable
   */
  double humidity;

  EngineState engine;

  //###########
  //   Other
  //###########

  Validity heart_rate_available;
  unsigned heart_rate;

  Validity blood_oxygen_available;

  /** blood oxygen saturation (SpO2) [percent] */
  unsigned blood_oxygen;

  Validity engine_noise_level_available;
  unsigned engine_noise_level;

  Validity voltage_available;

  /** Battery supply voltage information (if available) */
  double voltage;

  Validity battery_level_available;

  /** Battery supply information in percent (0.0 - 100.0; if available) */
  double battery_level;

  /** Switch state of the user inputs */
  SwitchState switch_state;

  double stall_ratio;
  Validity stall_ratio_available;

  DeviceInfo device;

  /**
   * Information about the "secondary" device, e.g. the GPS connected
   * "behind" the LXNAV Vario.
   */
  DeviceInfo secondary_device;

  FlarmData flarm;

#ifdef ANDROID
  GliderLinkData glink_data;
#endif

  void UpdateClock() noexcept;

  /**
   * Returns a #BrokenDate referring to the given time stamp (all
   * UTC).  This object's #date_time_utc and #time attributes are used
   * to calculate the date.
   *
   * @param other_time the time stamp (see attribute #time)
   */
  [[gnu::pure]]
  BrokenDateTime GetDateTimeAt(TimeStamp other_time) const noexcept;

  [[nodiscard]]
  constexpr bool MovementDetected() const noexcept {
    return ground_speed_available && ground_speed > 2;
  }

  /**
   * Sets a fake location, and marks it as "unavailable".  This is
   * used during startup to move the glider symbol to the home
   * waypoint.
   */
  constexpr void SetFakeLocation(const GeoPoint &_location,
                                 double _altitude) noexcept {
    location = _location;
    location_available.Clear();
    gps_altitude = _altitude;
    gps_altitude_available.Clear();
    gps_ellipsoid_altitude_available.Clear();
  }

  void ProvideTime(TimeStamp time) noexcept;
  void ProvideDate(const BrokenDate &date) noexcept;

  /**
   * Provide a "true" barometric altitude, but only use it if the
   * previous altitude was not present or the same/lower priority.
   */
  constexpr void ProvideBaroAltitudeTrue(double value) noexcept {
    baro_altitude = value;
    baro_altitude_weak = false;
    baro_altitude_available.Update(clock);
  }

  /**
   * Same as ProvideBaroAltitudeTrue(), but don't overwrite a "strong"
   * value.
   */
  constexpr void ProvideWeakBaroAltitude(double value) noexcept {
    if (baro_altitude_available && !baro_altitude_weak)
      /* don't overwrite "strong" value */
      return;

    baro_altitude = value;
    baro_altitude_weak = true;
    baro_altitude_available.Update(clock);
  }

  /**
   * Clear the barometric altitude value if it is "weak".
   */
  constexpr void ClearWeakBaroAltitude() noexcept {
    if (baro_altitude_available && baro_altitude_weak)
      baro_altitude_available.Clear();
  }

  /**
   * Provide pressure altitude above 1013 hPa, but only use it if
   * the previous altitude was not present or the same/lower priority.
   */
  constexpr void ProvidePressureAltitude(double value) noexcept {
    /* Replacing weak pressure (e.g. FLARM $PGRMZ) with strong pressure clears
       the FLARM igc mirror so IGCFix does not prefer stale igc_pressure_altitude.
       Logger igc from another sentence (e.g. $PLXVS) can be applied after. */
    if (pressure_altitude_available && pressure_altitude_weak)
      igc_pressure_altitude_available.Clear();

    pressure_altitude = value;
    pressure_altitude_weak = false;
    pressure_altitude_available.Update(clock);
  }

  /**
   * Same as ProvidePressureAltitude(), but don't overwrite a "strong"
   * value.
   */
  constexpr void ProvideWeakPressureAltitude(double value) noexcept {
    if (pressure_altitude_available && !pressure_altitude_weak)
      /* don't overwrite "strong" value */
      return;

    pressure_altitude = value;
    pressure_altitude_weak = true;
    pressure_altitude_available.Update(clock);
  }

  /**
   * Clear the pressure altitude value if it is "weak".
   */
  constexpr void ClearWeakPressureAltitude() noexcept {
    if (pressure_altitude_available && pressure_altitude_weak)
      pressure_altitude_available.Clear();
  }

  /**
   * Provide barometric altitude from a static pressure sensor, but
   * only use it if the previous altitude was not present or the
   * same/lower priority.
   */
  constexpr void ProvideStaticPressure(AtmosphericPressure value) noexcept {
    static_pressure = value;
    static_pressure_available.Update(clock);
  }

  /**
   * Provide dynamic pressure from a pitot tube.
   * Use only to compute indicated airspeed when static pressure is known.
   * When both pitot- and dynamic pressure are available use dynamic.
   */
  constexpr void ProvideDynamicPressure(AtmosphericPressure value) noexcept {
    dyn_pressure = value;
    dyn_pressure_available.Update(clock);
  }

  /**
   * Used to compute indicated airspeed
   * when static pressure is known.
   * Value already includes calibration data.
   */
  constexpr void ProvidePitotPressure(AtmosphericPressure value) noexcept {
    pitot_pressure = value;
    pitot_pressure_available.Update(clock);
  }

  /**
   * Used only as a config value that should be saved.
   *
   * Currently used for:
   *       battery voltage measurement (multiplier)
   *       offset between the pitot- and the static pressure sensor in hPa (zero).
   *       temperature sensor
   */
  constexpr void ProvideSensorCalibration(double value, double offset) noexcept {
    sensor_calibration_factor = value;
    sensor_calibration_offset = offset;
    sensor_calibration_available.Update(clock);
  }

  /**
   * Returns the aircraft location or GeoPoint::Invalid() if we don't
   * have a location.
   */
  [[nodiscard]]
  constexpr GeoPoint GetLocationOrInvalid() const noexcept {
    return location_available
      ? location
      : GeoPoint::Invalid();
  }

  /**
   * Returns the pressure altitude, and falls back to the barometric
   * altitude or the GPS altitude.  Returns `std::nullopt` if none is
   * available.
   */
  [[nodiscard]]
  constexpr std::optional<double> GetAnyAltitude() const noexcept {
    if (pressure_altitude_available)
      return pressure_altitude;

    if (baro_altitude_available)
      return baro_altitude;

    if (gps_altitude_available)
      return gps_altitude;

    return std::nullopt;
  }

  /**
   * Returns the GPS altitude, or `std::nullopt` if it is not
   * available.
   */
  [[nodiscard]]
  constexpr std::optional<double> GetGPSAltitude() const noexcept {
    if (gps_altitude_available)
      return gps_altitude;

    return std::nullopt;
  }

  /**
   * Set both true airspeed and indicated airspeed to this value
   * [m/s].  This is used by device drivers when it is not documented
   * whether the airspeed variable is TAS or IAS.
   */
  constexpr void ProvideBothAirspeeds(double as) noexcept {
    indicated_airspeed = true_airspeed = as;
    airspeed_available.Update(clock);
    airspeed_real = true;
  }

  /**
   * Set both true airspeed and indicated airspeed to two different
   * values [m/s].
   */
  constexpr void ProvideBothAirspeeds(double ias, double tas) noexcept {
    indicated_airspeed = ias;
    true_airspeed = tas;
    airspeed_available.Update(clock);
    airspeed_real = true;
  }

  /**
   * Set the true airspeed [m/s] and derive the indicated airspeed
   * from it, using the specified altitude [m].
   */
  void ProvideTrueAirspeedWithAltitude(double tas, double altitude) noexcept;

  /**
   * Set the indicated airspeed [m/s] and derive the true airspeed
   * from it, using the specified altitude [m].
   */
  void ProvideIndicatedAirspeedWithAltitude(double ias,
                                            double altitude) noexcept;

  /**
   * Set the true airspeed [m/s] and derive the indicated airspeed
   * from it, using the current altitude.
   */
  void ProvideTrueAirspeed(double tas) noexcept;

  /**
   * Set the indicated airspeed [m/s] and derive the true airspeed
   * from it, using the current altitude.
   */
  void ProvideIndicatedAirspeed(double ias) noexcept;

  /**
   * Set the gross, non-compensated, plain-old vertical speed vario value [m/s].
   */
  constexpr void ProvideNoncompVario(double value) noexcept {
    noncomp_vario = value;
    noncomp_vario_available.Update(clock);
  }

  /**
   * Set the barometric TE vario value [m/s].
   */
  constexpr void ProvideTotalEnergyVario(double value) noexcept {
    total_energy_vario = value;
    total_energy_vario_available.Update(clock);
  }

  /**
   * Set the barometric netto vario value [m/s].
   */
  constexpr void ProvideNettoVario(double value) noexcept {
    netto_vario = value;
    netto_vario_available.Update(clock);
  }

  /**
   * Set the external average wind value.
   */
  constexpr void ProvideExternalWind(const SpeedVector &value) noexcept {
    external_wind = value;
    external_wind_available.Update(clock);
  }

  /**
   * Set the external instantaneous wind value.
   */
  constexpr void
  ProvideExternalInstantaneousWind(const SpeedVector &value) noexcept {
    external_instantaneous_wind = value;
    external_instantaneous_wind_available.Update(clock);
  }

  /**
   * Clears all information, start with tabula rasa.
   */
  void Reset() noexcept;

  /**
   * Check the expiry time of the device connection with the wall
   * clock time.  This should be called from a periodic timer.  The
   * GPS time cannot be used here, because a disconnected device would
   * not update its GPS time.
   */
  void ExpireWallClock() noexcept;

  /**
   * Check expiry times of all attributes which have a time stamp
   * associated with them.  This should be called after the GPS time
   * stamp has been updated.
   */
  void Expire() noexcept;

  /**
   * Adds data from the specified object, unless already present in
   * this one.
   *
   * Note that this does not copy calculated values which are managed
   * outside of the NMEA parser.
   */
  void Complement(const NMEAInfo &add) noexcept;
};

static_assert(std::is_trivial<NMEAInfo>::value, "type is not trivial");
