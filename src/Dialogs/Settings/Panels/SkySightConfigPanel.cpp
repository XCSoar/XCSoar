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
#include "Formatter/TimeFormatter.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "Operation/PluggableOperationEnvironment.hpp"
#include "UIGlobals.hpp"
#include "Weather/SkySight/Account.hpp"
#include "Weather/SkySight/Parse.hpp"
#include "Weather/SkySight/SkySightClient.hpp"
#include "Weather/SkySight/SkySightRequest.hpp"
#include "Widget/RowFormWidget.hpp"
#include "net/http/Init.hpp"
#include "time/BrokenDateTime.hpp"
#include "ui/event/PeriodicTimer.hpp"

#include <chrono>
#include <ctime>
#include <exception>

class SkySightConfigPanel final : public RowFormWidget {
  enum Controls {
    ACCOUNT,
    STATUS,
    VALID_UNTIL,
  };

  Button *account_button = nullptr;

  /** The server's answer about the subscription comes in later. */
  UI::PeriodicTimer update_timer{[this]{ UpdateStatus(); }};

  /**
   * Does this device hold a connection that the server accepts, as
   * far as is known?
   */
  [[nodiscard]] static bool IsConnected() noexcept;

  void UpdateButton() noexcept;
  void UpdateStatus() noexcept;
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
  void Hide() noexcept override;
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

/**
 * What the "Status" row says.
 */
[[nodiscard]] static const char *
GetStatusText(const SkySightClient *skysight) noexcept
{
  if (!SkySight::AccountConnected())
    return _("Not connected");

  if (skysight == nullptr)
    return _("Connected");

  if (skysight->NeedsReconnect())
    return _("the connection has ended; connect again");

  using State = SkySight::AccountStatus::State;
  switch (skysight->GetAccountStatus().state) {
  case State::UNKNOWN:
    /* the server has not answered yet */
    break;

  case State::ACTIVE:
    return _("Active");

  case State::TRIAL:
    return C_("Status", "Trial");

  case State::EXPIRED:
    return C_("Status", "Expired");
  }

  return _("Connected");
}

void
SkySightConfigPanel::UpdateStatus() noexcept
{
  const auto skysight = DataGlobals::GetSkySight();
  SetText(STATUS, GetStatusText(skysight.get()));

  /* "YYYY-MM-DD" in the pilot's time zone */
  char valid_until[16] = "";
  if (skysight != nullptr && IsConnected()) {
    const auto &account = skysight->GetAccountStatus();

    /* the server reports a day in the past for some accounts that
       still have access; that day would only worry the pilot */
    if (account.expires > 0 &&
        (!account.has_access || account.expires > std::time(nullptr))) {
      const auto utc_offset =
        CommonInterface::GetComputerSettings().utc_offset;
      FormatISO8601(valid_until,
                    BrokenDateTime::FromUnixTime(
                      account.expires + utc_offset.AsSeconds()).GetDate());
    }
  }

  SetText(VALID_UNTIL, valid_until);
  SetRowAvailable(VALID_UNTIL, valid_until[0] != '\0');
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
    if (auto skysight = DataGlobals::GetSkySight()) {
      skysight->Init();
      skysight->RequestAccountStatus();
    }

  UpdateButton();
  UpdateStatus();
}

void
SkySightConfigPanel::Prepare(ContainerWindow &parent,
                             const PixelRect &rc) noexcept
{
  RowFormWidget::Prepare(parent, rc);

  account_button = AddButton(C_("Button", "Connect"), [this]() {
    OnAccountClicked();
  });
  AddReadOnly(_("Status"), nullptr, "");
  AddReadOnly(C_("Setting", "Valid Until"), nullptr, "");
  UpdateButton();
  UpdateStatus();
}

void
SkySightConfigPanel::Show(const PixelRect &rc) noexcept
{
  RowFormWidget::Show(rc);

  if (auto skysight = DataGlobals::GetSkySight())
    skysight->RequestAccountStatus();

  UpdateButton();
  UpdateStatus();
  update_timer.Schedule(std::chrono::seconds{1});
}

void
SkySightConfigPanel::Hide() noexcept
{
  update_timer.Cancel();
  RowFormWidget::Hide();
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
