// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/**
 * Warns once when no terrain is loaded but an airspace has a limit
 * above ground: such a limit is then taken above the terrain at the
 * airspace, or above sea level, and not above the ground below the
 * glider.
 */
class NoTerrainMonitor {
  bool done = false;

public:
  /**
   * Call regularly from the UI thread once the map is up.  Waits for
   * the terrain to load and for other dialogs to close, so that the
   * message is not hidden.
   */
  void Check() noexcept;
};
