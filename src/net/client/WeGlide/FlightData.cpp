// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "FlightData.hpp"

#include <boost/json.hpp>

#include <limits>

namespace WeGlide {

/** Empty when the key is missing or not a string. */
static std::string_view
GetStringOrEmpty(const boost::json::object &object,
                 std::string_view key) noexcept
{
  const auto *value = object.if_contains(key);
  if (value == nullptr || !value->is_string())
    return {};

  return value->as_string();
}

/** False when the key is missing or not an integer in range. */
template<typename T>
static bool
GetInteger(const boost::json::object &object, std::string_view key,
           T &out) noexcept
{
  const auto *value = object.if_contains(key);
  if (value == nullptr)
    return false;

  if (value->is_int64()) {
    const auto v = value->as_int64();
    if (v < 0 || static_cast<uint64_t>(v) >
        static_cast<uint64_t>(std::numeric_limits<T>::max()))
      return false;

    out = static_cast<T>(v);
    return true;
  }

  if (value->is_uint64()) {
    const auto v = value->as_uint64();
    if (v > static_cast<uint64_t>(std::numeric_limits<T>::max()))
      return false;

    out = static_cast<T>(v);
    return true;
  }

  return false;
}

std::optional<FlightData>
ParseFlightData(const boost::json::value &json) noexcept
try {
  if (!json.is_array() || json.as_array().empty())
    return std::nullopt;

  const auto &first = json.as_array().at(0);
  if (!first.is_object())
    return std::nullopt;

  const auto &flight = first.as_object();

  /* value-initialised: StaticString buffers must start out empty
     when the reply omits the user and aircraft objects */
  FlightData flight_data{};
  if (!GetInteger(flight, "id", flight_data.flight_id) ||
      /* zero is not a flight id; treat the upload as failed */
      flight_data.flight_id == 0)
    return std::nullopt;

  flight_data.scoring_date = GetStringOrEmpty(flight, "scoring_date");
  flight_data.registration = GetStringOrEmpty(flight, "registration");
  flight_data.competition_id = GetStringOrEmpty(flight, "competition_id");

  if (const auto *user = flight.if_contains("user");
      user != nullptr && user->is_object()) {
    const auto &user_object = user->as_object();
    GetInteger(user_object, "id", flight_data.user.id);
    flight_data.user.name = GetStringOrEmpty(user_object, "name");
  }

  if (const auto *aircraft = flight.if_contains("aircraft");
      aircraft != nullptr && aircraft->is_object()) {
    const auto &aircraft_object = aircraft->as_object();
    GetInteger(aircraft_object, "id", flight_data.aircraft.id);
    flight_data.aircraft.name = GetStringOrEmpty(aircraft_object, "name");
    flight_data.aircraft.kind = GetStringOrEmpty(aircraft_object, "kind");
    flight_data.aircraft.sc_class =
      GetStringOrEmpty(aircraft_object, "sc_class");
  }

  return flight_data;
} catch (...) {
  return std::nullopt;
}

} // namespace WeGlide
