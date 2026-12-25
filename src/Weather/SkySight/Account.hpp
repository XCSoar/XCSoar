// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "net/client/auth/StoredToken.hpp"

#include <cstdint>

namespace SkySight {

/** The OAuth tokens of the connected SkySight account. */
struct AccountToken : Net::Client::Auth::StoredToken {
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
