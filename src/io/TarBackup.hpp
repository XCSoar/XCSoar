// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "BackupPaths.hpp"
#include "system/Path.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

class OperationEnvironment;
class OutputStream;
class Reader;

/**
 * Shall this archive entry (a relative path with '/' separators) be
 * left out?  May be empty (nothing is excluded).
 */
using ArchiveExcludePathFn = std::function<bool(std::string_view)>;

/**
 * Create a tar archive of all files under @p source_root,
 * writing to the given output stream.
 *
 * Any error - a file that cannot be opened or read, say - fails the
 * whole backup; a file that shall not end up in the archive (one the
 * program is writing right now, say) is the @p exclude callback's
 * business.
 *
 * The caller is responsible for opening/committing/closing
 * the stream.
 */
bool
CreateBackup(Path source_root, OutputStream &output,
             const ArchiveExcludePathFn &exclude,
             OperationEnvironment &env,
             unsigned &created_files,
             std::string &error_message) noexcept;

/**
 * Restore files from a tar archive read from the given reader
 * into @p destination_root.
 *
 * The caller is responsible for opening the stream.
 *
 * @param restored_files receives where each restored file was put
 * @param failed_files receives where each file that could not be put
 * in place should have gone
 */
bool
RestoreBackup(Reader &input, Path destination_root,
              const ArchiveExcludePathFn &exclude,
              OperationEnvironment &env,
              std::vector<AllocatedPath> &restored_files,
              std::vector<AllocatedPath> &failed_files,
              std::string &error_message) noexcept;
