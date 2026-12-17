// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "net/client/auth/StoredToken.hpp"

namespace SoaringScoring {

/** No refresh token: SoaringScoring access tokens do not expire. */
struct AccountToken : Net::Client::Auth::StoredToken {};

[[nodiscard]] AccountToken
LoadAccountToken() noexcept;

void
SaveAccountToken(const AccountToken &account) noexcept;

void
ClearAccountToken() noexcept;

/** True when a token is stored and its expiry, if set, is still ahead. */
[[nodiscard]] bool
AccountConnected() noexcept;

/** True when the key is absent. The Services page can turn it off. */
[[nodiscard]] bool
AutomaticUpload() noexcept;

} // namespace SoaringScoring
