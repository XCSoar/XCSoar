// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/**
 * The account is not a setting: its tokens are in the profile, see
 * Weather/SkySight/Account.hpp.
 */
struct SkySightSettings {
  /** Download what the map shows without being asked? */
  bool auto_update;

  void SetDefaults() noexcept {
    auto_update = true;
  }
};
