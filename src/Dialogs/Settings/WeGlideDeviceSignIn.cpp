// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "WeGlideDeviceSignIn.hpp"

#include "DeviceSignIn.hpp"
#include "Dialogs/CoFunctionDialog.hpp"
#include "Dialogs/Message.hpp"
#include "Language/Language.hpp"
#include "Operation/PluggableOperationEnvironment.hpp"
#include "UIGlobals.hpp"
#include "net/client/WeGlide/Account.hpp"
#include "net/client/WeGlide/Auth.hpp"
#include "net/client/WeGlide/Settings.hpp"
#include "net/http/Init.hpp"

#ifdef HAVE_ZXING
#include "Resources.hpp"
#include "ui/canvas/Icon.hpp"
#endif

bool
WeGlideAccountConnected() noexcept
{
  return !WeGlide::LoadAccountToken().access_token.empty();
}

void
ForgetWeGlideAccount() noexcept
{
  WeGlide::SaveAccountToken({});
}

bool
RunWeGlideDeviceSignIn() noexcept
{
  WeGlide::SetSignInOpen(true);
  struct ClearSignIn {
    ~ClearSignIn() noexcept {
      WeGlide::SetSignInOpen(false);
    }
  } clear_sign_in;

#ifdef HAVE_ZXING
  /* Local, so the bitmap is gone before the screen shuts down. */
  MaskedIcon mark;
  try {
    mark.LoadResource(IDB_WEGLIDE_ALL);
  } catch (...) {
  }
#endif

  const std::string token_url = WeGlideSettings::Url("/auth/token");
  const auto granted = RunDeviceSignIn(
    "WeGlide", token_url.c_str(), WeGlide::kOAuthClientId,
    WeGlideSettings::Url("/auth/device/authorize"),
    WeGlide::AuthorizeForm(),
#ifdef HAVE_ZXING
    mark.IsDefined() ? &mark : nullptr
#else
    nullptr
#endif
    );
  if (!granted)
    return false;

  WeGlide::AccountToken account;
  account.access_token = granted->token.access_token;
  account.refresh_token = granted->token.refresh_token;
  account.access_expires_at = granted->access_expires_at;
  WeGlide::SaveAccountToken(account, false);

  if (account.user_id == 0 && !account.access_token.empty()) {
    try {
      PluggableOperationEnvironment env;
      const auto id_known = ShowCoFunctionDialog(
        UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
        "WeGlide", WeGlide::EnsureUserId(*Net::curl, account), &env);
      if (id_known && *id_known)
        WeGlide::SaveAccountToken(account);
    } catch (...) {
    }
  }

  ShowMessageBox(_("Connected"), "WeGlide", MB_OK);
  return true;
}
