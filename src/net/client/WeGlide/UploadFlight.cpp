// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "UploadFlight.hpp"
#include "Account.hpp"
#include "Error.hpp"
#include "Settings.hpp"
#include "net/http/Progress.hpp"
#include "lib/curl/CoStreamRequest.hxx"
#include "lib/curl/Easy.hxx"
#include "lib/curl/Mime.hxx"
#include "lib/curl/Setup.hxx"
#include "lib/curl/Slist.hxx"
#include "json/ParserOutputStream.hxx"
#include "system/ConvertPathName.hpp"
#include "system/Path.hpp"

#include <fmt/format.h>

#include <string>

namespace WeGlide {

static CurlMime
MakeUploadFlightMime(CURL *easy, uint_least32_t glider_type,
                     Path igc_path)
{
  CurlMime mime{easy};
  mime.Add("file").Filename("igc_file").FileData(NarrowPathName{igc_path});
  mime.Add("aircraft_id").Data(fmt::format_int{glider_type}.c_str());

  return mime;
}

Co::Task<boost::json::value>
UploadFlight(CurlGlobal &curl, uint_least32_t glider_type,
             Path igc_path,
             ProgressListener &progress,
             std::string_view access_token)
{
  if (!HasAccessToken(access_token))
    throw std::runtime_error{"No WeGlide access token"};

  const std::string url = WeGlideSettings::Url("/igcfile");

  CurlEasy easy{url.c_str()};
  Curl::Setup(easy);
  const Net::ProgressAdapter progress_adapter{easy, progress};

  CurlSlist headers;
  ApplyAuthorization(easy, headers, BearerHeader(access_token));

  const auto mime = MakeUploadFlightMime(easy.Get(), glider_type,
                                         igc_path);
  easy.SetMimePost(mime.get());

  Json::ParserOutputStream parser;
  const auto response =
    co_await Curl::CoStreamRequest(curl, std::move(easy), parser);
  auto body = parser.Finish();

  if (response.status != 201)
    throw ResponseToException(response.status, body);

  co_return body;
}

} // namespace WeGlide
