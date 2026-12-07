// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SoaringScoringDeviceSignIn.hpp"

#include "DeviceSignIn.hpp"
#include "Dialogs/Message.hpp"
#include "Language/Language.hpp"
#include "net/client/SoaringScoring/Account.hpp"
#include "net/client/SoaringScoring/Auth.hpp"

bool
RunSoaringScoringDeviceSignIn() noexcept
{
  const auto granted = RunDeviceSignIn(
    "SoaringScoring", SoaringScoring::kTokenUrl.data(),
    SoaringScoring::kOAuthClientId,
    std::string{SoaringScoring::kDeviceAuthorizeUrl},
    SoaringScoring::AuthorizeForm());
  if (!granted)
    return false;

  SoaringScoring::AccountToken account;
  account.access_token = granted->token.access_token;
  account.access_expires_at = granted->access_expires_at;
  SoaringScoring::SaveAccountToken(account);
  ShowMessageBox(_("Connected"), "SoaringScoring", MB_OK);
  return true;
}
