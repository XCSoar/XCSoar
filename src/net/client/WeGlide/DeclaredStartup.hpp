// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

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
class Waypoints;

namespace WeGlide {

/**
 * One startup download of the declared task. Owned by NetComponents
 * and cancelled from BeginShutdown(). The coroutine stays on the
 * network thread. TaskCommit() runs on the UI thread.
 */
class DeclaredStartup final
{
  CurlGlobal &curl;

  UI::Notify notify{[this] { OnNotify(); }};
  Net::AsyncTask task;

  WeGlideSettings settings;
  TaskBehaviour task_behaviour;
  AccountToken account;
  std::string refresh_at_start;
  uint32_t user_id_at_start = 0;
  RefreshResult refresh;
  std::unique_ptr<OrderedTask> downloaded;
  std::exception_ptr error;
  const Waypoints *waypoints = nullptr;
  unsigned commit_serial     = 0;
  NullOperationEnvironment progress;

public:
  explicit DeclaredStartup(CurlGlobal &_curl) noexcept;
  ~DeclaredStartup() noexcept;

  DeclaredStartup(const DeclaredStartup &)            = delete;
  DeclaredStartup &operator=(const DeclaredStartup &) = delete;

  void BeginShutdown() noexcept;

  /** UI thread. Does nothing unless the option is on and signed in. */
  void Start(unsigned commit_serial_at_start) noexcept;

private:
  [[nodiscard]] Co::InvokeTask Run();
  void OnCompletion(std::exception_ptr error) noexcept;
  void OnNotify() noexcept;
  void SaveRefresh() noexcept;
};

} // namespace WeGlide
