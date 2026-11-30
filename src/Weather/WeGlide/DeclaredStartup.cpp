// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DeclaredStartup.hpp"

#include "BackendComponents.hpp"
#include "Components.hpp"
#include "DataComponents.hpp"
#include "Device/Declaration.hpp"
#include "Device/Descriptor.hpp"
#include "Device/MultipleDevices.hpp"
#include "Dialogs/Message.hpp"
#include "Engine/Task/Factory/ValidationError.hpp"
#include "Engine/Task/Ordered/OrderedTask.hpp"
#include "Engine/Waypoint/Waypoints.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "LogFile.hpp"
#include "Logger/ExternalLogger.hpp"
#include "Message.hpp"
#include "NMEA/MoreData.hpp"
#include "Protection.hpp"
#include "Simulator.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "Task/ValidationErrorStrings.hpp"
#include "lib/curl/Global.hxx"
#include "net/client/WeGlide/DownloadTask.hpp"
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
  Disarm();
  declare_notify.ClearNotification();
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
  const auto &weglide  = computer.weglide;
  if (!weglide.enabled) return;
  if (!weglide.download_declared && !weglide.declare_logger) return;

  settings      = weglide;
  commit_serial = commit_serial_at_start;
  account       = LoadAccountToken();

  const bool want_download =
    weglide.download_declared && data_components != nullptr &&
    data_components->waypoints != nullptr && HasLogin(account);

  if (!want_download) {
    ArmDeclare();
    return;
  }

  task_behaviour   = computer.task;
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
                                             /* The waypoint database
                                                must not be touched from
                                                this thread; task points
                                                are matched with it later
                                                on the UI thread, by
                                                CheckDuplicateWaypoints(). */
                                             nullptr,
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
    MaybeArm();
    return;
  }

  if (!downloaded) {
    LogFmt("WeGlide: no declared task");
    MaybeArm();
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

  if (!manager.TaskCommit(*downloaded)) {
    /* The commit failed and left the previous task active. Say so,
       and auto declare that task instead of the download. */
    LogFmt("WeGlide: activating the declared task failed");
    Message::AddMessage(_("Could not activate the downloaded task."));
    downloaded.reset();
    /* The failed commit above still moved the serial. */
    ArmDeclare();
    return;
  }

  const auto &name = downloaded->GetName();
  StaticString<256> text;
  if (name.empty())
    text.Format(_("Downloaded the task declared on %s."), "WeGlide");
  else
    text.Format(
      _("Downloaded task \"%s\" declared on %s."), name.c_str(), "WeGlide");
  Message::AddMessage(text.c_str());
  downloaded.reset();
  /* The commit above moved the serial. Arm records that new value. */
  ArmDeclare();
}

[[gnu::pure]]
static bool
LoggerReady(unsigned attempted) noexcept
{
  if (backend_components == nullptr || backend_components->devices == nullptr)
    return false;

  for (DeviceDescriptor *device : *backend_components->devices) {
    if (device == nullptr) continue;
    if (!device->CanDeclare()) continue;
    const unsigned index = device->GetIndex();
    if (index < 8 && (attempted & (1u << index)) != 0) continue;
    if (device->GetState() != PortState::READY) continue;
    if (device->IsOccupied()) continue;
    if (ExternalLogger::LoggerHasFix(device->GetData()) &&
        device->SecondFlarmHeard())
      return true;
  }
  return false;
}

/** True once every declarable port has been asked. */
static bool
LoggersAttempted(unsigned attempted) noexcept
{
  if (backend_components == nullptr || backend_components->devices == nullptr)
    return false;

  bool any = false;
  for (DeviceDescriptor *device : *backend_components->devices) {
    if (device == nullptr || !device->CanDeclare()) continue;
    any = true;
    const unsigned index = device->GetIndex();
    if (index >= 8 || (attempted & (1u << index)) == 0) return false;
  }
  return any;
}

void
DeclaredStartup::OnGPSUpdate(const MoreData &)
{
  /* Declare opens a dialog and then drops this listener. Doing that
     from inside the broadcast frees the list iterator. */
  if (declare_pending && !declare_busy)
    declare_notify.SendNotification();
}

void
DeclaredStartup::Listen(bool on) noexcept
{
  if (on == listening) return;
  if (on)
    CommonInterface::AddListener(*this);
  else
    CommonInterface::RemoveListener(*this);
  listening = on;
}

void
DeclaredStartup::Disarm() noexcept
{
  declare_pending = false;
  Listen(false);
}

void
DeclaredStartup::ArmDeclare() noexcept
{
  if (!settings.declare_logger || is_simulator()) return;
  if (backend_components == nullptr ||
      backend_components->protected_task_manager == nullptr)
    return;

  armed_serial = backend_components->protected_task_manager->GetCommitSerial();
  declare_pending = true;
  declare_attempted = 0;
  Listen(true);
  TryDeclare();
}

void
DeclaredStartup::MaybeArm() noexcept
{
  if (backend_components == nullptr ||
      backend_components->protected_task_manager == nullptr)
    return;
  if (backend_components->protected_task_manager->GetCommitSerial() !=
      commit_serial)
    return;
  ArmDeclare();
}

void
DeclaredStartup::TryDeclare() noexcept
{
  if (!declare_pending || declare_busy || task.IsShuttingDown()) return;

  if (backend_components == nullptr ||
      backend_components->protected_task_manager == nullptr ||
      data_components == nullptr || data_components->waypoints == nullptr) {
    Disarm();
    return;
  }

  auto &manager = *backend_components->protected_task_manager;
  if (manager.GetCommitSerial() != armed_serial) {
    Disarm();
    return;
  }

  /* A logger that already has a fix is asked now. One that is still
     waiting for its own fix stays pending, so a second port is not
     missed. */
  if (!LoggerReady(declare_attempted)) return;

  std::unique_ptr<OrderedTask> active(manager.TaskClone());
  if (!active) {
    Disarm();
    return;
  }

  const auto errors = active->CheckTask();
  if (IsError(errors)) {
    Disarm();
    ShowMessageBox(
      getTaskValidationErrors(errors), _("Declare task"), MB_ICONEXCLAMATION);
    return;
  }

  const auto &computer = CommonInterface::GetComputerSettings();
  const Declaration decl(computer.logger, computer.plane, active.get());

  declare_busy = true;
  ExternalLogger::Declare(decl,
                          data_components->waypoints->GetHome().get(),
                          false,
                          &declare_attempted);
  declare_busy = false;

  if (LoggersAttempted(declare_attempted)) Disarm();
}

} // namespace WeGlide
