// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Client.hpp"
#include "AppKey.hpp"
#include "co/Task.hxx"
#include "io/StringOutputStream.hxx"
#include "json/Serialize.hxx"
#include "lib/curl/CoRequest.hxx"
#include "lib/curl/Easy.hxx"
#include "lib/curl/Global.hxx"
#include "lib/curl/Setup.hxx"
#include "lib/curl/Slist.hxx"
#include "lib/fmt/RuntimeError.hxx"

#include <boost/json.hpp>

#include <cstdint>
#include <string>

namespace FFVL {

static constexpr const char *BASE_URL = "https://data.ffvl.fr/api/v2";

Co::Task<void>
PushPosition(CurlGlobal &curl, const char *tracker_key, const Fix &fix)
{
  CurlEasy easy{(std::string{BASE_URL} + "/trackers").c_str()};
  Curl::Setup(easy);
  easy.SetTimeout(60);
  easy.SetFailOnError(false);

  CurlSlist headers;
  headers.Append((std::string{"X-FFVL-API-Key: "} +
                  std::string{GetAppKey()}).c_str());
  headers.Append((std::string{"X-FFVL-Tracker-Key: "} +
                  tracker_key).c_str());
  headers.Append("Content-Type: application/json");
  easy.SetRequestHeaders(headers.Get());
  easy.SetPost();

  const auto ts = std::chrono::system_clock::to_time_t(fix.timestamp);

  boost::json::object payload{
    {"ts", (std::int64_t)ts},
    {"latitude", fix.location.latitude.Degrees()},
    {"longitude", fix.location.longitude.Degrees()},
    {"heading", fix.heading},
    {"flying_state", fix.flying ? 1 : 0},
  };
  if (fix.altitude >= 0)
    payload.emplace("altitude", fix.altitude);

  StringOutputStream json_stream;
  Json::Serialize(json_stream, payload);
  auto json = std::move(json_stream).GetValue();
  easy.SetRequestBody(json);

  const auto response = co_await Curl::CoRequest(curl, std::move(easy));
  if (response.status == 429)
    throw RateLimitError("FFVL rate limited");
  if (response.status != 200)
    throw FmtRuntimeError("FFVL position upload failed with HTTP {}: {}",
                          response.status, response.body);
}

} // namespace FFVL
