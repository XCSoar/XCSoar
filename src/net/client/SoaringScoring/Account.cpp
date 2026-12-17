// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Account.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Profile.hpp"
#include "time/SystemClock.hxx"

namespace SoaringScoring {
namespace {

constexpr Net::Client::Auth::TokenProfileKeys kTokenKeys{
  ProfileKeys::SoaringScoringAccessToken,
  {},
  ProfileKeys::SoaringScoringAccessExpiry,
};

} // namespace

AccountToken
LoadAccountToken() noexcept
{
  return AccountToken{Net::Client::Auth::LoadStoredToken(kTokenKeys)};
}

void
SaveAccountToken(const AccountToken &account) noexcept
{
  Net::Client::Auth::SaveStoredToken(kTokenKeys, account);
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
