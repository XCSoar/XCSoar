// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Protocol.hpp"
#include "Settings.hpp"
#include "Client.hpp"

#include "io/StringOutputStream.hxx"
#include "json/Serialize.hxx"
#include "lib/fmt/RuntimeError.hxx"

#include <boost/json.hpp>

using std::string_view_literals::operator""sv;

namespace PureTrack {

/* Application key issued by PureTrack for XCSoar.
 * See https://github.com/XCSoar/XCSoar/issues/1626 */
static constexpr char APP_KEY[] = "ptk_JWfMEFag91HXad-CtkE3F7PLpSWA6P7D";

static unsigned
MapVehicleType(Settings::VehicleType type) noexcept
{
  switch (type) {
  case Settings::VehicleType::GLIDER:
    return 1;
  case Settings::VehicleType::TOW:
    return 2;
  case Settings::VehicleType::HELICOPTER:
    return 3;
  case Settings::VehicleType::PARACHUTE:
    return 4;
  case Settings::VehicleType::DROP_PLANE:
    return 5;
  case Settings::VehicleType::HANGGLIDER_FLEX:
  case Settings::VehicleType::HANGGLIDER_RIGID:
    return 6;
  case Settings::VehicleType::PARAGLIDER:
    return 7;
  case Settings::VehicleType::POWERED_AIRCRAFT:
    return 8;
  case Settings::VehicleType::JET:
    return 9;
  case Settings::VehicleType::UFO:
    return 10;
  case Settings::VehicleType::HOT_AIR_BALLOON:
    return 11;
  case Settings::VehicleType::AIRSHIP:
    return 12;
  case Settings::VehicleType::DRONE:
    return 13;
  case Settings::VehicleType::GYROCOPTER:
    return 16;
  case Settings::VehicleType::PARAMOTOR:
    return 17;
  case Settings::VehicleType::CROPDUSTER:
    return 18;
  case Settings::VehicleType::ROCKET:
    return 19;
  case Settings::VehicleType::SEA_PLANE:
    return 48;
  case Settings::VehicleType::AMPHIBIAN:
    return 49;
  case Settings::VehicleType::TILTROTOR:
    return 50;
  case Settings::VehicleType::JET_SUPER:
    return 51;
  case Settings::VehicleType::JET_HEAVY:
    return 52;
  case Settings::VehicleType::JET_MEDIUM:
    return 53;
  case Settings::VehicleType::JET_LIGHT:
    return 54;
  case Settings::VehicleType::TURBOPROP_HEAVY:
    return 55;
  case Settings::VehicleType::TURBOPROP_MEDIUM:
    return 56;
  case Settings::VehicleType::TURBOPROP_LIGHT:
    return 57;
  case Settings::VehicleType::PLANE_TWIN_ENGINE:
    return 58;
  case Settings::VehicleType::PARAGLIDER_HIKER:
    return 82;
  case Settings::VehicleType::COUNT:
    break;
  }

  return 1;
}

static boost::json::object
BuildPoint(const Sample &sample)
{
  boost::json::object point;
  point.emplace("ts",
                (std::int64_t)std::chrono::system_clock::to_time_t(
                  sample.timestamp));
  point.emplace("lat", sample.location.latitude.Degrees());
  point.emplace("lng", sample.location.longitude.Degrees());
  if (sample.altitude_available)
    point.emplace("alt", sample.altitude);
  if (sample.speed_available)
    point.emplace("speed", sample.speed);
  if (sample.course_available)
    point.emplace("course", sample.course);
  if (sample.vertical_speed_available)
    point.emplace("vspeed", sample.vertical_speed);

  return point;
}

std::string
BuildInsertRequestBody(const Settings &settings, const Sample &sample)
{
  boost::json::object request;
  request.emplace("key", std::string_view{APP_KEY});
  request.emplace("deviceID", std::string_view{settings.device_id});
  request.emplace("type", MapVehicleType(settings.vehicle_type));

  if (!settings.label.empty())
    request.emplace("label", std::string_view{settings.label});

  if (!settings.rego.empty())
    request.emplace("rego", std::string_view{settings.rego});

  boost::json::array points;
  points.emplace_back(BuildPoint(sample));
  request.emplace("points", std::move(points));

  StringOutputStream os;
  Json::Serialize(os, request);
  return std::move(os).GetValue();
}

static unsigned
GetUnsigned(const boost::json::object &o, std::string_view key) noexcept
{
  auto i = o.find(key);
  if (i == o.end() || !i->value().is_int64())
    return 0;

  const auto value = i->value().as_int64();
  return value >= 0 ? (unsigned)value : 0;
}

InsertResponse
ParseInsertResponse(unsigned status, const boost::json::value &body)
{
  InsertResponse response;
  response.http_code = status;

  if (!body.is_object())
    return response;

  const auto &o = body.as_object();
  if (auto i = o.find("success"sv); i != o.end() && i->value().is_bool())
    response.success = i->value().as_bool();

  /* The body's http_code is informational; keep the real HTTP status
     when the body does not carry one. */
  if (const auto http_code = GetUnsigned(o, "http_code"sv); http_code != 0)
    response.http_code = http_code;
  response.trackers_received = GetUnsigned(o, "trackers_received"sv);
  /* PureTrack spells this response field "recieved". */
  response.total_points_received = GetUnsigned(o, "total_points_recieved"sv);
  response.total_points_inserted = GetUnsigned(o, "total_points_inserted"sv);
  return response;
}

std::runtime_error
ResponseToException(unsigned status, const boost::json::value &body)
{
  if (!body.is_object())
    return FmtRuntimeError("PureTrack status {}", status);

  const auto &o = body.as_object();

  if (auto i = o.find("message"sv); i != o.end() && i->value().is_string())
    return FmtRuntimeError("PureTrack status {}: {}",
                           status,
                           (std::string_view)i->value().as_string());

  if (auto i = o.find("error"sv); i != o.end() && i->value().is_string())
    return FmtRuntimeError("PureTrack status {}: {}",
                           status,
                           (std::string_view)i->value().as_string());

  return FmtRuntimeError("PureTrack status {}", status);
}

} // namespace PureTrack
