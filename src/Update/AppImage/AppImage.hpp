// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "system/Path.hpp"
#include "util/VersionNumber.hxx"

#include <optional>
#include <string_view>

/*
 * Replacing the running XCSoar AppImage with a new one.
 */

/**
 * The running AppImage ($APPIMAGE), if XCSoar may replace it: a
 * regular file owned by this user, in a directory this user can write
 * (the new image is staged next to it, so replacing it is atomic).
 *
 * @return nullptr if XCSoar does not run as an AppImage, or cannot
 * replace it
 */
AllocatedPath
FindReplaceableAppImage() noexcept;

/**
 * Parse the name of a published AppImage,
 * "XCSoar-<version>-<architecture>.AppImage".  It only decides which
 * file on a storage device is worth offering; the version that counts
 * is the one ReadXCSoarVersion() returns.
 *
 * @return the version, or std::nullopt if @a name is not an XCSoar
 * AppImage for @a architecture
 */
[[gnu::pure]]
std::optional<VersionNumber>
ParseAppImageFileName(std::string_view name,
                      std::string_view architecture) noexcept;
