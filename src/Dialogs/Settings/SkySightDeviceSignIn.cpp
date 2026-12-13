// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SkySightDeviceSignIn.hpp"

#include "DeviceSignIn.hpp"
#include "Dialogs/Message.hpp"
#include "Language/Language.hpp"
#include "Weather/SkySight/Account.hpp"
#include "Weather/SkySight/Auth.hpp"

bool
RunSkySightDeviceSignIn() noexcept
{
  const auto granted = RunDeviceSignIn(
    "SkySight", SkySight::TOKEN_URL.data(),
    SkySight::OAUTH_CLIENT_ID,
    std::string{SkySight::DEVICE_AUTHORIZE_URL},
    SkySight::AuthorizeForm());
  if (!granted)
    return false;

  SkySight::AccountToken account;
  account.access_token = granted->token.access_token;
  account.refresh_token = granted->token.refresh_token;
  account.access_expires_at = granted->access_expires_at;
  SkySight::SaveAccountToken(account);
  ShowMessageBox(_("Connected"), "SkySight", MB_OK);
  return true;
}
