// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/**
 * This namespace provides access to several user interface actions.
 * These are usually triggered by the user, for example by
 * (configurable) InputEvents or by hard-coded button handlers.  This
 * API is meant to be lean, without too many header dependencies.
 */
namespace UIActions {
  enum class ExitAction {
    NONE,
    QUIT,
    REBOOT,
    POWER_OFF,
    /** start the replaced AppImage ($APPIMAGE) again, with the same
        options */
    RESTART_APPIMAGE,
  };

  void SignalShutdown(bool force);

  /**
   * Shut down without asking, like SignalShutdown(true), and then do
   * @a action, e.g. reboot after an update.  REBOOT and POWER_OFF
   * only where SystemPower::GetCapabilities() allows them.
   */
  void Exit(ExitAction action);

  bool CheckShutdown() noexcept;

  [[gnu::pure]]
  ExitAction GetExitAction() noexcept;

  /**
   * Switch to the traffic radar page.
   */
  void ShowTrafficRadar();

  void ShowThermalAssistant();

  void ShowHorizon();
};
