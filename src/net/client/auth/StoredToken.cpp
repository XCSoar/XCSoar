// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "StoredToken.hpp"

#include "Profile/Profile.hpp"

namespace Net::Client::Auth {

StoredToken
LoadStoredToken(TokenProfileKeys keys) noexcept
{
  StoredToken token;
  Profile::Get(keys.access_token, token.access_token);
  if (!keys.refresh_token.empty())
    Profile::Get(keys.refresh_token, token.refresh_token);
  unsigned expiry = 0;
  if (Profile::Get(keys.access_expiry, expiry))
    token.access_expires_at = expiry;
  return token;
}

void
SaveStoredToken(TokenProfileKeys keys, const StoredToken &token) noexcept
{
  Profile::Set(keys.access_token, token.access_token);
  if (!keys.refresh_token.empty())
    Profile::Set(keys.refresh_token, token.refresh_token);
  Profile::Set(keys.access_expiry, token.access_expires_at);
  Profile::Save();
}

} // namespace Net::Client::Auth
