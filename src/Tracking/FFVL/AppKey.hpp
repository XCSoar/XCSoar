// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <string_view>

namespace FFVL {

/**
 * The API key issued by the FFVL for XCSoar, requested via
 * opendata@ffvl.fr — see https://github.com/XCSoar/XCSoar/issues/3621.
 * Empty until issued; while empty, nothing is uploaded (the Glue
 * skips the request).  Since XCSoar is open-source, the key ships
 * inside every build once issued; the FFVL accepts this — each
 * pilot's tracker key remains the real authentication.
 */
[[gnu::const]]
std::string_view
GetAppKey() noexcept;

} // namespace FFVL
