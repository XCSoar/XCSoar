// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DeclaredStartup.hpp"

#include "BackendComponents.hpp"
#include "Components.hpp"
#include "DataComponents.hpp"
#include "DownloadTask.hpp"
#include "Engine/Task/Ordered/OrderedTask.hpp"
#include "Engine/Waypoint/Waypoints.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "LogFile.hpp"
#include "Message.hpp"
#include "Protection.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "lib/curl/Global.hxx"
#include "util/StaticString.hxx"

#include <stdexcept>

namespace WeGlide {

DeclaredStartup::DeclaredStartup(CurlGlobal &_curl) noexcept
    : curl(_curl), task(_curl.GetEventLoop())
{
}

DeclaredStartup::~DeclaredStartup() noexcept
{
  BeginShutdown();
}

void
DeclaredStartup::SaveRefresh() noexcept
{
  const bool learned = account.user_id != 0 && user_id_at_start == 0;
  CommitRefresh(account, refresh, refresh_at_start, learned);
}

void
DeclaredStartup::BeginShutdown() noexcept
{
  task.BeginShutdown();
  notify.ClearNotification();
  SaveRefresh();
  downloaded.reset();
  error = nullptr;
}

void
DeclaredStartup::Start(unsigned commit_serial_at_start) noexcept
{
  if (task.IsShuttingDown() || task.IsRunning()) return;

  const auto &computer = CommonInterface::GetComputerSettings();
  if (!computer.weglide.enabled || !computer.weglide.download_declared) return;

  account = LoadAccountToken();
  if (!HasLogin(account)) return;

  if (data_components == nullptr || data_components->waypoints == nullptr)
    return;

  settings         = computer.weglide;
  task_behaviour   = computer.task;
  waypoints        = data_components->waypoints.get();
  commit_serial    = commit_serial_at_start;
  refresh_at_start = account.refresh_token;
  user_id_at_start = account.user_id;
  refresh          = {};
  downloaded.reset();
  error = nullptr;

  task.Start(Run(), BIND_THIS_METHOD(OnCompletion));
}

Co::InvokeTask
DeclaredStartup::Run()
{
  refresh = co_await RefreshAccount(curl, account);
  if (task.IsShuttingDown()) co_return;
  if (refresh.outcome == RefreshOutcome::FAILED)
    throw std::runtime_error("WeGlide sign-in refresh failed");

  if (RequestUserId(settings.pilot_id, account.user_id) == 0)
    co_await EnsureUserId(curl, account);

  const auto user_id = RequestUserId(settings.pilot_id, account.user_id);
  if (user_id == 0) throw std::runtime_error("No WeGlide user id");

  downloaded = co_await DownloadDeclaredTask(curl,
                                             settings,
                                             task_behaviour,
                                             waypoints,
                                             progress,
                                             account.access_token,
                                             user_id);
}

void
DeclaredStartup::OnCompletion(std::exception_ptr completion_error) noexcept
{
  if (completion_error) error = std::move(completion_error);
  if (!task.IsShuttingDown()) notify.SendNotification();
}

void
DeclaredStartup::OnNotify() noexcept
{
  if (task.IsShuttingDown()) return;

  SaveRefresh();

  if (error) {
    LogError(error, "WeGlide declared task");
    error = nullptr;
    downloaded.reset();
    return;
  }

  if (!downloaded) {
    LogFmt("WeGlide: no declared task");
    return;
  }

  if (backend_components == nullptr ||
      backend_components->protected_task_manager == nullptr ||
      data_components == nullptr || data_components->waypoints == nullptr) {
    downloaded.reset();
    return;
  }

  auto &manager = *backend_components->protected_task_manager;
  if (manager.GetCommitSerial() != commit_serial) {
    LogFmt("WeGlide: declared task left inactive");
    downloaded.reset();
    return;
  }

  auto &way_points = *data_components->waypoints;
  {
    const ScopeSuspendAllThreads suspend;
    downloaded->CheckDuplicateWaypoints(way_points);
    way_points.Optimise();
  }

  if (manager.GetCommitSerial() != commit_serial) {
    LogFmt("WeGlide: declared task left inactive");
    downloaded.reset();
    return;
  }

  manager.TaskCommit(*downloaded);

  const auto &name = downloaded->GetName();
  if (name.empty())
    Message::AddMessage(_("Download Declaration"));
  else {
    StaticString<192> text;
    text.Format("%s: %s", _("Download Declaration"), name.c_str());
    Message::AddMessage(text.c_str());
  }
  downloaded.reset();
}

} // namespace WeGlide
