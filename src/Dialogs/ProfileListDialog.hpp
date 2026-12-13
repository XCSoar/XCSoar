// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Repository/FileType.hpp"

class Path;
class AllocatedPath;

/**
 * Manage (create, copy, delete) the profiles, or the files of one of
 * the #Profile::companion_types.
 */
void
ProfileListDialog(FileType type);

/**
 * Let the user select a profile file, or a file of one of the
 * #Profile::companion_types.  Returns the absolute path of the
 * selected file or an empty string if the user has cancelled the
 * dialog.
 */
AllocatedPath
SelectProfileDialog(Path selected_path, FileType type);
