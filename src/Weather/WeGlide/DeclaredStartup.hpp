// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Blackboard/BlackboardListener.hpp"
#include "Engine/Task/TaskBehaviour.hpp"
#include "Operation/Operation.hpp"
#include "co/InvokeTask.hxx"
#include "net/AsyncTask.hpp"
#include "net/client/WeGlide/Account.hpp"
#include "net/client/WeGlide/Settings.hpp"
#include "ui/event/Notify.hpp"

#include <exception>
#include <memory>
#include <string>

class CurlGlobal;
class OrderedTask;

namespace WeGlide {

/**
 * One startup download of the declared task, and an optional wait
 * until a logger can take the active task. Owned by NetComponents
 * and cancelled from BeginShutdown(). The coroutine stays on the
 * network thread. TaskCommit() and the declaration run on the UI
 * thread.
 */
class DeclaredStartup final : public NullBlackboardListener {
  CurlGlobal &curl;

  UI::Notify notify{[this] { OnNotify(); }};
  /** Runs TryDeclare() outside the blackboard listener loop. */
  UI::Notify declare_notify{[this] { TryDeclare(); }};
  Net::AsyncTask task;

  WeGlideSettings settings;
  TaskBehaviour task_behaviour;
  AccountToken account;
  std::string refresh_at_start;
  uint32_t user_id_at_start = 0;
  RefreshResult refresh;
  std::unique_ptr<OrderedTask> downloaded;
  std::exception_ptr error;
  unsigned commit_serial     = 0;
  unsigned armed_serial      = 0;
  bool listening             = false;
  bool declare_pending       = false;
  bool declare_busy          = false;
  /** Device indices already asked. A logger without a fix stays clear. */
  unsigned declare_attempted = 0;
  NullOperationEnvironment progress;

public:
  explicit DeclaredStartup(CurlGlobal &_curl) noexcept;
  ~DeclaredStartup() noexcept;

  DeclaredStartup(const DeclaredStartup &)            = delete;
  DeclaredStartup &operator=(const DeclaredStartup &) = delete;

  void BeginShutdown() noexcept;

  /**
   * UI thread. Downloads when that option is on and the pilot is
   * signed in. Arms auto declare even when the download is off.
   */
  void Start(unsigned commit_serial_at_start) noexcept;

private:
  [[nodiscard]] Co::InvokeTask Run();
  void OnCompletion(std::exception_ptr error) noexcept;
  void OnNotify() noexcept;
  void SaveRefresh() noexcept;

  void OnGPSUpdate(const MoreData &basic) override;
  void Listen(bool on) noexcept;
  void Disarm() noexcept;
  void ArmDeclare() noexcept;
  /** Arm only while the startup task is still the active one. */
  void MaybeArm() noexcept;
  void TryDeclare() noexcept;
};

} // namespace WeGlide
