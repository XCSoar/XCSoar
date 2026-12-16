// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Settings.hpp"
#include "Client.hpp"
#include "time/PeriodClock.hpp"
#include "co/InvokeTask.hxx"
#include "net/AsyncTask.hpp"

#include <atomic>
#include <chrono>

struct MoreData;
struct DerivedInfo;
class CurlGlobal;

namespace FFVL {

class Glue final {
  CurlGlobal &curl;

  PeriodClock clock;

  Settings settings;

  Net::AsyncTask task;

  /** The fix captured by OnTimer() for the running Tick(). */
  Fix fix;

  /**
   * No request before this time: #MIN_INTERVAL after the previous
   * request ended, or longer after the server's rate limit.
   */
  std::atomic<std::chrono::steady_clock::time_point> next_request{};

public:
  explicit Glue(CurlGlobal &_curl) noexcept;

  void BeginShutdown() noexcept;

  void SetSettings(const Settings &_settings);

  void OnTimer(const MoreData &basic, const DerivedInfo &calculated);

private:
  Co::InvokeTask Tick(Settings settings);
  void OnCompletion(std::exception_ptr error) noexcept;
};

} // namespace FFVL
