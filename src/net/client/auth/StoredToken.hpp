// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace Net::Client::Auth {

/** OAuth tokens of a signed-in account, as persisted in the profile. */
struct StoredToken {
  std::string access_token;
  std::string refresh_token;
  /** Unix seconds; 0 means "not set". */
  uint32_t access_expires_at = 0;
};

/**
 * The profile keys under which one service stores its StoredToken.
 * An empty @p refresh_token key means the service stores none.
 */
struct TokenProfileKeys {
  std::string_view access_token;
  std::string_view refresh_token;
  std::string_view access_expiry;
};

/** Read one service's StoredToken from the profile. */
[[nodiscard]] StoredToken
LoadStoredToken(TokenProfileKeys keys) noexcept;

/**
 * Write one service's StoredToken into the profile and save the
 * profile to disk now: a refresh token that is lost after the server
 * has consumed its predecessor cannot be recovered.
 */
void
SaveStoredToken(TokenProfileKeys keys, const StoredToken &token) noexcept;

} // namespace Net::Client::Auth
