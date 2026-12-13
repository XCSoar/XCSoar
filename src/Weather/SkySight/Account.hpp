// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>
#include <string>

namespace SkySight {

/** The OAuth tokens of the connected SkySight account. */
struct AccountToken {
  std::string access_token;

  /**
   * Single use: every refresh returns a new one, and the server
   * drops the connection when an old one is presented again.
   */
  std::string refresh_token;

  /** Unix seconds; 0 means "not set". */
  uint32_t access_expires_at = 0;

  /**
   * Can this device obtain an access token without asking the
   * pilot?
   *
   * @param now Unix seconds
   */
  [[nodiscard]] bool IsConnectedAt(uint32_t now) const noexcept {
    return !refresh_token.empty() ||
      (!access_token.empty() &&
       (access_expires_at == 0 || now < access_expires_at));
  }
};

[[nodiscard]] AccountToken
LoadAccountToken() noexcept;

/**
 * Store the tokens in the profile and write the profile to disk now:
 * a refresh token that is lost after the server has consumed its
 * predecessor cannot be recovered.
 */
void
SaveAccountToken(const AccountToken &account) noexcept;

void
ClearAccountToken() noexcept;

/** See AccountToken::IsConnectedAt(). */
[[nodiscard]] bool
AccountConnected() noexcept;

} // namespace SkySight
