// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "util/VersionNumber.hxx"

#include <optional>
#include <string_view>

/**
 * Parse the name of a published APK, "XCSoar-<version>.apk".  It only
 * decides which file on a storage device is worth offering; the
 * version that counts is the one in the APK.
 *
 * @return the version, or std::nullopt if @a name is not such a name
 */
[[gnu::pure]]
std::optional<VersionNumber>
ParseApkFileName(std::string_view name) noexcept;
