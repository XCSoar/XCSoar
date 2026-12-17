// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "util/StaticString.hxx"

#include <cstdint>

namespace FFVL {

/**
 * The FFVL server rate-limits to 60 requests per minute per IP; ask
 * for at least this much time between two positions.
 */
static constexpr unsigned MIN_INTERVAL = 5;

struct Settings {
  bool enabled;

  /** Pilot's tracking key, sent in the X-FFVL-Tracker-Key header. */
  StaticString<33> tracker_key;

  /** Tracking interval in seconds. */
  unsigned interval;

  void SetDefaults() {
    enabled = false;
    tracker_key.clear();
    interval = 60;
  }
};

} // namespace FFVL
