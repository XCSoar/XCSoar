// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SkySightConfigPanel.hpp"

#ifdef HAVE_HTTP

#include "DataGlobals.hpp"
#include "Dialogs/CoFunctionDialog.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/Settings/SkySightDeviceSignIn.hpp"
#include "Form/Button.hpp"
#include "Language/Language.hpp"
#include "Operation/PluggableOperationEnvironment.hpp"
#include "UIGlobals.hpp"
#include "Weather/SkySight/Account.hpp"
#include "Weather/SkySight/SkySightClient.hpp"
#include "Weather/SkySight/SkySightRequest.hpp"
#include "Widget/RowFormWidget.hpp"
#include "net/http/Init.hpp"

#include <exception>

class SkySightConfigPanel final : public RowFormWidget {
  Button *account_button = nullptr;

  /**
   * Does this device hold a connection that the server accepts, as
   * far as is known?
   */
  [[nodiscard]] static bool IsConnected() noexcept;

  void UpdateButton() noexcept;
  void OnAccountClicked() noexcept;

  /**
   * @return false if the pilot has decided to stay connected
   */
  bool Disconnect() noexcept;

public:
  SkySightConfigPanel()
    :RowFormWidget(UIGlobals::GetDialogLook()) {}

  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;
  void Show(const PixelRect &rc) noexcept override;
};

bool
SkySightConfigPanel::IsConnected() noexcept
{
  if (!SkySight::AccountConnected())
    return false;

  /* a connection the server has turned down can only be replaced */
  const auto skysight = DataGlobals::GetSkySight();
  return skysight == nullptr || !skysight->NeedsReconnect();
}

void
SkySightConfigPanel::UpdateButton() noexcept
{
  if (account_button != nullptr)
    account_button->SetCaption(IsConnected()
                               ? C_("Button", "Disconnect")
                               : C_("Button", "Connect"));
}

bool
SkySightConfigPanel::Disconnect() noexcept
{
  /* the tokens stay valid at SkySight until they are revoked there;
     forgetting them here is not enough */
  bool revoked = false;
  if (Net::curl != nullptr) {
    /* throws on error; false if the pilot has cancelled */
    const auto revoke = [](const SkySight::AccountToken &token) {
      PluggableOperationEnvironment env;
      return ShowCoFunctionDialog(
        UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
        C_("Button", "Disconnect"),
        SkySightRequest::RevokeAccount(*Net::curl, token),
        &env).has_value();
    };

    try {
      const auto token = SkySight::LoadAccountToken();
      revoked = revoke(token);

      /* a renewal that was under way may have replaced the refresh
         token while that dialog was open; SkySight knows the
         connection by the new one then */
      if (const auto renewed = SkySight::LoadAccountToken();
          revoked && !renewed.refresh_token.empty() &&
          renewed.refresh_token != token.refresh_token)
        revoked = revoke(renewed);
    } catch (...) {
      revoked = false;
      ShowError(std::current_exception(), "SkySight");
    }
  }

  if (!revoked &&
      ShowMessageBox(_("The connection could not be ended at SkySight. "
                       "Remove it from this device anyway?"),
                     "SkySight", MB_YESNO | MB_ICONQUESTION) != IDYES)
    return false;

  SkySight::ClearAccountToken();
  return true;
}

void
SkySightConfigPanel::OnAccountClicked() noexcept
{
  const bool changed = IsConnected()
    ? Disconnect()
    : RunSkySightDeviceSignIn();

  if (changed)
    if (auto skysight = DataGlobals::GetSkySight())
      skysight->Init();

  UpdateButton();
}

void
SkySightConfigPanel::Prepare(ContainerWindow &parent,
                             const PixelRect &rc) noexcept
{
  RowFormWidget::Prepare(parent, rc);

  account_button = AddButton(C_("Button", "Connect"), [this]() {
    OnAccountClicked();
  });
  UpdateButton();
}

void
SkySightConfigPanel::Show(const PixelRect &rc) noexcept
{
  RowFormWidget::Show(rc);
  UpdateButton();
}

std::unique_ptr<Widget>
CreateSkySightConfigPanel()
{
  return std::make_unique<SkySightConfigPanel>();
}

#else

std::unique_ptr<Widget>
CreateSkySightConfigPanel()
{
  return {};
}

#endif
