// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Client.hpp"
#include "io/StringOutputStream.hxx"
#include "json/Serialize.hxx"

#include <boost/json.hpp>

#include <cstdint>

namespace FFVL {

std::string
SerializePosition(const Fix &fix)
{
  const auto ts = std::chrono::system_clock::to_time_t(fix.timestamp);

  boost::json::object payload{
    {"ts", (std::int64_t)ts},
    {"latitude", fix.location.latitude.Degrees()},
    {"longitude", fix.location.longitude.Degrees()},
  };
  /* the schema defines heading 0 as North, so an unknown heading
     must be omitted, not sent as 0 */
  if (fix.heading_available)
    payload.emplace("heading", fix.heading);
  payload.emplace("flying_state", fix.flying ? 1 : 0);
  if (fix.altitude >= 0)
    payload.emplace("altitude", fix.altitude);

  StringOutputStream json_stream;
  Json::Serialize(json_stream, payload);
  return std::move(json_stream).GetValue();
}

} // namespace FFVL
