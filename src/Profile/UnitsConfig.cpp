// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "UnitsConfig.hpp"
#include "Keys.hpp"
#include "Map.hpp"
#include "Units/Settings.hpp"
#include "Units/UnitsGlue.hpp"

static constexpr bool
ValidSpeedUnit(Unit unit) noexcept
{
  return unit == Unit::KILOMETER_PER_HOUR || unit == Unit::KNOTS ||
    unit == Unit::STATUTE_MILES_PER_HOUR || unit == Unit::METER_PER_SECOND ||
    unit == Unit::FEET_PER_MINUTE;
}

static bool
GetSpeedUnit(const ProfileMap &map, std::string_view key, Unit &value_r)
{
  Unit tmp;
  if (!map.GetEnum(key, tmp) || !ValidSpeedUnit(tmp))
    return false;

  value_r = tmp;
  return true;
}

static constexpr bool
ValidDistanceUnit(Unit unit) noexcept
{
  return unit == Unit::KILOMETER || unit == Unit::NAUTICAL_MILES ||
    unit == Unit::STATUTE_MILES || unit == Unit::METER ||
    unit == Unit::FEET || unit == Unit::FLIGHT_LEVEL;
}

static bool
GetDistanceUnit(const ProfileMap &map, std::string_view key, Unit &value_r)
{
  Unit tmp;
  if (!map.GetEnum(key, tmp) || !ValidDistanceUnit(tmp))
    return false;

  value_r = tmp;
  return true;
}

static bool
GetAltitudeUnit(const ProfileMap &map, std::string_view key, Unit &value_r)
{
  Unit tmp;
  if (!map.GetEnum(key, tmp) || !ValidDistanceUnit(tmp))
    return false;

  value_r = tmp;
  return true;
}

static constexpr bool
ValidTemperatureUnit(Unit unit) noexcept
{
  return unit == Unit::KELVIN || unit == Unit::DEGREES_CELCIUS ||
    unit == Unit::DEGREES_FAHRENHEIT;
}

static bool
GetTemperatureUnit(const ProfileMap &map, std::string_view key, Unit &value_r)
{
  Unit tmp;
  if (!map.GetEnum(key, tmp) || !ValidTemperatureUnit(tmp))
    return false;

  value_r = tmp;
  return true;
}

static bool
GetVerticalSpeedUnit(const ProfileMap &map, std::string_view key, Unit &value_r)
{
  Unit tmp;
  if (!map.GetEnum(key, tmp) || !ValidSpeedUnit(tmp))
    return false;

  value_r = tmp;
  return true;
}

static constexpr bool
ValidPressureUnit(Unit unit) noexcept
{
  return unit == Unit::HECTOPASCAL || unit == Unit::MILLIBAR ||
    unit == Unit::TORR || unit == Unit::INCH_MERCURY;
}

static bool
GetPressureUnit(const ProfileMap &map, std::string_view key, Unit &value)
{
  Unit tmp;
  if (!map.GetEnum(key, tmp) || !ValidPressureUnit(tmp))
    return false;

  value = tmp;
  return true;
}

static constexpr bool
ValidWingLoadingUnit(Unit unit)
{
  return unit == Unit::KG_PER_M2 || unit == Unit::LB_PER_FT2;
}

static bool
GetWingLoadingUnit(const ProfileMap &map, std::string_view key, Unit &value)
{
  Unit tmp;
  if (!map.GetEnum(key, tmp) || !ValidWingLoadingUnit(tmp))
    return false;

  value = tmp;
  return true;
}

static constexpr bool
ValidMassUnit(Unit unit)
{
  return unit == Unit::KG || unit == Unit::LB;
}

static bool
GetMassUnit(const ProfileMap &map, std::string_view key, Unit &value)
{
  Unit tmp;
  if (!map.GetEnum(key, tmp) || !ValidMassUnit(tmp))
    return false;

  value = tmp;
  return true;
}

static constexpr bool
ValidRotationUnit(Unit unit) noexcept
{
  return unit == Unit::HZ || unit == Unit::RPM;
}

static bool
GetRotationUnit(const ProfileMap &map, std::string_view key, Unit &value)
{
  Unit tmp;
  if (!map.GetEnum(key, tmp) || !ValidRotationUnit(tmp))
    return false;

  value = tmp;
  return true;
}

void
Profile::LoadUnits(const ProfileMap &map, UnitSetting &config)
{
  config = Units::LoadFromOSLanguage();

  GetSpeedUnit(map, ProfileKeys::SpeedUnitsValue, config.speed_unit);
  config.wind_speed_unit = config.speed_unit;
  GetSpeedUnit(map, ProfileKeys::TaskSpeedUnitsValue, config.task_speed_unit);
  GetDistanceUnit(map, ProfileKeys::DistanceUnitsValue, config.distance_unit);
  GetAltitudeUnit(map, ProfileKeys::AltitudeUnitsValue, config.altitude_unit);
  GetTemperatureUnit(map, ProfileKeys::TemperatureUnitsValue,
                     config.temperature_unit);
  GetVerticalSpeedUnit(map, ProfileKeys::LiftUnitsValue,
                       config.vertical_speed_unit);
  GetPressureUnit(map, ProfileKeys::PressureUnitsValue, config.pressure_unit);
  GetWingLoadingUnit(map, ProfileKeys::WingLoadingUnitValue,
                     config.wing_loading_unit);
  GetMassUnit(map, ProfileKeys::MassUnitValue, config.mass_unit);
  GetRotationUnit(map, ProfileKeys::RotationUnitValue, config.rotation_unit);
}
