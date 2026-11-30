// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <span>

class SoundUtil {
public:
  static bool Play(const char *resource_name, unsigned volume_percent);

  /**
   * Play the sounds one after another, replacing a sequence which is
   * still playing. Every clip uses @p volume_percent.
   */
  static bool PlaySequence(std::span<const char *const> resource_names,
                           unsigned volume_percent);
};
