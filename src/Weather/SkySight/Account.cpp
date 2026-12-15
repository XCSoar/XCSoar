// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Account.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Profile.hpp"
#include "time/SystemClock.hxx"

namespace SkySight {

AccountToken
LoadAccountToken() noexcept
{
  AccountToken account;
  Profile::Get(ProfileKeys::SkySightAccessToken, account.access_token);
  Profile::Get(ProfileKeys::SkySightRefreshToken, account.refresh_token);
  unsigned expiry = 0;
  if (Profile::Get(ProfileKeys::SkySightAccessExpiry, expiry))
    account.access_expires_at = expiry;
  return account;
}

void
SaveAccountToken(const AccountToken &account) noexcept
{
  Profile::Set(ProfileKeys::SkySightAccessToken, account.access_token);
  Profile::Set(ProfileKeys::SkySightRefreshToken, account.refresh_token);
  Profile::Set(ProfileKeys::SkySightAccessExpiry,
               account.access_expires_at);
  Profile::Save();
}

void
ClearAccountToken() noexcept
{
  SaveAccountToken({});
}

bool
AccountConnected() noexcept
{
  return LoadAccountToken().IsConnectedAt(UnixNow());
}

} // namespace SkySight
