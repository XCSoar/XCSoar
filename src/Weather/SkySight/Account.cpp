// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Account.hpp"
#include "Profile/Keys.hpp"
#include "time/SystemClock.hxx"

namespace SkySight {
namespace {

constexpr Net::Client::Auth::TokenProfileKeys kTokenKeys{
  ProfileKeys::SkySightAccessToken,
  ProfileKeys::SkySightRefreshToken,
  ProfileKeys::SkySightAccessExpiry,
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
  return LoadAccountToken().IsConnectedAt(UnixNow());
}

} // namespace SkySight
