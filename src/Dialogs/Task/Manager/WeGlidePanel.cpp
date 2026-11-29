// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "WeGlidePanel.hpp"
#include "WeGlideTasksPanel.hpp"

#ifdef HAVE_HTTP

#include "Internal.hpp"
#include "Dialogs/CoFunctionDialog.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/InternalLink.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/Settings/Panels/WeGlideConfigPanel.hpp"
#include "Widget/RowFormWidget.hpp"
#include "net/http/Init.hpp"
#include "net/client/WeGlide/Account.hpp"
#include "net/client/WeGlide/DownloadTask.hpp"
#include "Engine/Task/Ordered/OrderedTask.hpp"
#include "Operation/PluggableOperationEnvironment.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "Components.hpp"
#include "DataComponents.hpp"
#include "Task/QRScanner.hpp"

#include <stdexcept>

static bool
WeGlideReady()
{
  const auto &settings = CommonInterface::GetComputerSettings().weglide;
  if (settings.enabled &&
      (settings.IsConfigured() ||
       !WeGlide::LoadAccountToken().access_token.empty()))
    return true;

  ShowConfigPanel("WeGlide", CreateWeGlideConfigPanel);
  const auto &again = CommonInterface::GetComputerSettings().weglide;
  return again.enabled &&
    (again.IsConfigured() ||
     !WeGlide::LoadAccountToken().access_token.empty());
}

class WeGlideActionsPanel final : public RowFormWidget {
  TaskManagerDialog &dialog;
  WeGlidePanel &parent;

  std::unique_ptr<OrderedTask> &active_task;
  bool *task_modified;

public:
  WeGlideActionsPanel(TaskManagerDialog &_dialog, WeGlidePanel &_parent,
                      std::unique_ptr<OrderedTask> &_active_task,
                      bool *_task_modified) noexcept
    :RowFormWidget(_dialog.GetLook()),
     dialog(_dialog), parent(_parent),
     active_task(_active_task), task_modified(_task_modified) {}

  void OnDownloadClicked() noexcept;

  void Prepare(ContainerWindow &parent,
               const PixelRect &rc) noexcept override;
};

static Co::Task<std::unique_ptr<OrderedTask>>
DownloadDeclaredAuthorised(const ComputerSettings &settings,
                           WeGlide::AccountToken &account,
                           WeGlide::RefreshOutcome &outcome,
                           const Waypoints *waypoints,
                           ProgressListener &progress)
{
  outcome = co_await WeGlide::RefreshAccount(*Net::curl, account);
  if (WeGlide::RequestUserId(settings.weglide.pilot_id,
                             account.user_id) == 0)
    co_await WeGlide::EnsureUserId(*Net::curl, account);

  const auto user_id =
    WeGlide::RequestUserId(settings.weglide.pilot_id, account.user_id);
  if (user_id == 0)
    throw std::runtime_error{_("Failed")};

  auto task = WeGlide::DownloadDeclaredTask(*Net::curl, settings.weglide,
                                            settings.task, waypoints,
                                            progress, account.access_token,
                                            user_id);
  co_return co_await task;
}

void
WeGlideActionsPanel::OnDownloadClicked() noexcept
try {
  const auto &settings = CommonInterface::GetComputerSettings();
  WeGlide::AccountToken account = WeGlide::LoadAccountToken();
  if (WeGlide::RequestUserId(settings.weglide.pilot_id,
                             account.user_id) == 0 &&
      account.access_token.empty()) {
    ShowConfigPanel("WeGlide", CreateWeGlideConfigPanel);
    return;
  }

  const std::string refresh_at_start = account.refresh_token;
  const uint32_t user_id_at_start = account.user_id;
  WeGlide::RefreshOutcome outcome = WeGlide::RefreshOutcome::UNCHANGED;
  struct SaveOnExit {
    WeGlide::AccountToken &account;
    WeGlide::RefreshOutcome &outcome;
    const std::string &refresh_at_start;
    uint32_t user_id_at_start;

    ~SaveOnExit() noexcept {
      const bool learned = account.user_id != 0 && user_id_at_start == 0;
      const auto profile = WeGlide::LoadAccountToken().refresh_token;
      if (!WeGlide::ShouldSaveRefreshedAccount(outcome, profile,
                                              refresh_at_start, learned))
        return;
      WeGlide::SaveAccountToken(account);
    }
  } save_on_exit{account, outcome, refresh_at_start, user_id_at_start};

  PluggableOperationEnvironment env;
  const auto *waypoints = data_components->waypoints.get();

  auto task = ShowCoFunctionDialog(dialog.GetMainWindow(), GetLook(),
                                   _("Download"),
                                   DownloadDeclaredAuthorised(settings,
                                                              account,
                                                              outcome,
                                                              waypoints,
                                                              env),
                                   &env);
  if (!task)
    return;

  if (!*task) {
    ShowMessageBox(_("No task"), _("Error"), MB_OK|MB_ICONEXCLAMATION);
    return;
  }

  active_task = (*task)->Clone(settings.task);
  *task_modified = true;
  dialog.ResetTaskView();

  dialog.SwitchToEditTab();
} catch (const std::runtime_error &e) {
  ShowError(std::current_exception(), _("Download"));
}

void
WeGlideActionsPanel::Prepare([[maybe_unused]] ContainerWindow &_parent,
                             [[maybe_unused]] const PixelRect &rc) noexcept
{
  enum Controls {
    DOWNLOAD_DECLARATION,
    MY_TASKS,
    DECLARED_TASKS,
    COMPETITIONS_TODAY,
    RECENT_SCORES,
  };

  AddButton(_("Download Declaration"), [this](){
    if (WeGlideReady())
      OnDownloadClicked();
  });

  AddButton(_("My Tasks"), [this](){
    if (WeGlideReady())
      parent.SetCurrent(parent.PAGE_USER);
  });

  AddButton(_("Declared Tasks"), [this](){
    if (WeGlideReady())
      parent.SetCurrent(parent.PAGE_PUBLIC_DECLARED);
  });

  AddButton(_("Competitions Today"), [this](){
    if (WeGlideReady())
      parent.SetCurrent(parent.PAGE_DAILY_COMPETITIONS);
  });

  AddButton(_("Recent Scores"), [this](){
    if (WeGlideReady())
      parent.SetCurrent(parent.PAGE_RECENT_SCORES);
  });

  /* WeGlide draws its task QR as an XCTrack task ("XCTSK:"), which
     the scanner already loads.  Hidden where there is no camera. */
  if (HaveQRScanner())
    AddButton(_("Scan QR Code"), [](){ ScanTaskQRCode(); });
}

WeGlidePanel::WeGlidePanel(TaskManagerDialog &dialog,
                           std::unique_ptr<OrderedTask> &_active_task,
                           bool *_task_modified) noexcept
{
  Add(std::make_unique<WeGlideActionsPanel>(dialog, *this,
                                            _active_task, _task_modified));
  Add(CreateWeGlideTasksPanel(dialog, WeGlideTaskSelection::USER,
                              _active_task, _task_modified));
  Add(CreateWeGlideTasksPanel(dialog, WeGlideTaskSelection::PUBLIC_DECLARED,
                              _active_task, _task_modified));
  Add(CreateWeGlideTasksPanel(dialog, WeGlideTaskSelection::DAILY_COMPETITIONS,
                              _active_task, _task_modified));
  Add(CreateWeGlideTasksPanel(dialog, WeGlideTaskSelection::RECENT_SCORES,
                              _active_task, _task_modified));
}

void
WeGlidePanel::ReClick() noexcept
{
  if (GetCurrentIndex() > 0)
    SetCurrent(PAGE_ACTIONS);
  else
    PagerWidget::ReClick();
}

void
WeGlidePanel::Show(const PixelRect &rc) noexcept
{
  SetCurrent(PAGE_ACTIONS);
  PagerWidget::Show(rc);
}

#endif
