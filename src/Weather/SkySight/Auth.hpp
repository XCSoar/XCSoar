// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "net/client/auth/DeviceFlow.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace SkySight {

/**
 * Public OAuth client id.  It identifies the app and is not a secret.
 *
 * TODO: this is the client SkySight issued for testing; replace it
 * with the client registered for XCSoar before a release.
 */
inline constexpr std::string_view OAUTH_CLIENT_ID{
  "partner_MPjxg6PrzpaS6oToAvt_VkMk"};

/**
 * "forecast:route" is not used yet.  It is requested now so that
 * pilots need not connect again when routing arrives.
 */
inline constexpr std::string_view OAUTH_SCOPE{
  "forecast:tiles account:status forecast:route"};

inline constexpr std::string_view DEVICE_AUTHORIZE_URL{
  "https://skysight.io/oauth/device"};

inline constexpr std::string_view TOKEN_URL{
  "https://skysight.io/oauth/token"};

inline constexpr std::string_view REVOKE_URL{
  "https://skysight.io/oauth/revoke"};

/**
 * The JSON API.  The access token is sent to URLs below this prefix
 * and nowhere else; the tile host takes signed URLs instead.
 */
inline constexpr std::string_view API_URL{
  "https://skysight.io/api/v2"};

/**
 * Replace the access token when it has less than this many seconds
 * left.  It lives one hour.  Every refresh consumes the refresh
 * token, so a wide margin would only rotate it more often.
 */
inline constexpr uint32_t ACCESS_REFRESH_MARGIN = 5 * 60;

[[nodiscard]] inline std::string
AuthorizeForm()
{
  return Net::Client::Auth::DeviceAuthorizeForm(OAUTH_CLIENT_ID,
                                                OAUTH_SCOPE);
}

} // namespace SkySight
