// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Account.hpp"
#include "lib/curl/Easy.hxx"
#include "lib/curl/Slist.hxx"

#include <string>

namespace WeGlide {

void
ApplyAuthorization(CurlEasy &easy,
                   CurlSlist &headers,
                   std::string_view authorization)
{
  if (authorization.empty()) return;
  /* curl_slist_append copies the text. string_view is not terminated. */
  const std::string text{authorization};
  headers.Append(text.c_str());
  easy.SetRequestHeaders(headers.Get());
}

} // namespace WeGlide
