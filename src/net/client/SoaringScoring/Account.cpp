// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Account.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Profile.hpp"
#include "time/SystemClock.hxx"

namespace SoaringScoring {

AccountToken
LoadAccountToken() noexcept
{
  AccountToken account;
  Profile::Get(ProfileKeys::SoaringScoringAccessToken,
               account.access_token);
  unsigned expiry = 0;
  if (Profile::Get(ProfileKeys::SoaringScoringAccessExpiry, expiry))
    account.access_expires_at = expiry;
  return account;
}

void
SaveAccountToken(const AccountToken &account) noexcept
{
  Profile::Set(ProfileKeys::SoaringScoringAccessToken,
               account.access_token);
  Profile::Set(ProfileKeys::SoaringScoringAccessExpiry,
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
  const auto account = LoadAccountToken();
  if (account.access_token.empty())
    return false;
  if (account.access_expires_at == 0)
    return true;
  return UnixNow() < account.access_expires_at;
}

bool
AutomaticUpload() noexcept
{
  bool enabled = true;
  Profile::Get(ProfileKeys::SoaringScoringAutomaticUpload, enabled);
  return enabled;
}

} // namespace SoaringScoring
