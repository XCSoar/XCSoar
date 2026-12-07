// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "util/StaticString.hxx"

#include <boost/json/fwd.hpp>

#include <cstdint>
#include <optional>

namespace WeGlide {

/** The reply to a successful IGC upload (a flight object). */
struct FlightData {
  struct User {
    uint32_t id = 0;
    StaticString<0x80> name;
  };

  struct Aircraft {
    uint32_t id = 0;
    StaticString<0x40> name;
    StaticString<4> kind;  // 'MG' - motor aircraft,...
    StaticString<10> sc_class;
  };

  uint64_t flight_id = 0;
  User user;
  Aircraft aircraft;
  uint32_t uploaded_aircraft_id = 0;
  StaticString<0x40> uploaded_aircraft_name;
  StaticString<0x40> scoring_date;
  StaticString<0x40> registration;
  StaticString<0x40> competition_id;
};

/**
 * Read the flight object from the first element of a successful
 * upload reply. Optional fields (scoring_date, registration,
 * competition_id, user and aircraft names, aircraft kind and scoring
 * class) may be missing or null, as in the live API. Only the flight
 * id is required.
 *
 * Returns std::nullopt when the reply does not even contain a flight
 * id; the caller treats that as a failed upload.
 */
[[nodiscard]] std::optional<FlightData>
ParseFlightData(const boost::json::value &json) noexcept;

} // namespace WeGlide
