// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "system/Path.hpp"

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
