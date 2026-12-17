// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <string_view>

namespace FFVL {

/**
 * The API key issued by the FFVL for XCSoar — see
 * https://github.com/XCSoar/XCSoar/issues/3621.
 *
 * The FFVL does not wish this key to be shared in the public
 * open-source repository, so it is not committed: it is empty unless
 * the build injects it via -DFFVL_APP_KEY=\"...\".  While empty,
 * nothing is uploaded (the Glue skips the request) and the settings
 * panel shows FFVL tracking as unavailable.  Each pilot's tracker
 * key remains the real per-pilot authentication.
 */
[[gnu::const]]
std::string_view
GetAppKey() noexcept;

} // namespace FFVL
