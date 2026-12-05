// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "AvailableFile.hpp"
#include "util/VersionNumber.hxx"

#include <list>
#include <string>
#include <string_view>
#include <vector>

/**
 * A stable XCSoar release announced by a "type = software-update"
 * entry.  These are not files for the File Manager, so they are kept
 * apart from #FileRepository::files.
 */
struct SoftwareRecord {
  /** The build target, e.g. "UNIX" or "ANDROID". */
  std::string target;

  VersionNumber version;

  /** Absolute URI of the release (download page or package). */
  std::string uri;
};

/**
 * The announced contents of a remote file repository.  These are the
 * files that can be downloaded by the XCSoar user.
 */
struct FileRepository {
  typedef std::list<AvailableFile> FileList;
  typedef FileList::const_iterator const_iterator;

  FileList files;

  std::vector<SoftwareRecord> software;

  void Clear() {
    files.clear();
    software.clear();
  }

  [[gnu::pure]]
  const_iterator begin() const {
    return files.begin();
  }

  [[gnu::pure]]
  const_iterator end() const {
    return files.end();
  }

  [[gnu::pure]]
  const AvailableFile *FindByName(const char *name) const;

  /**
   * Find the newest release for the given build target.
   *
   * @return the record, or nullptr if no release for this target is
   * newer than @a running
   */
  [[gnu::pure]]
  const SoftwareRecord *
  FindSoftwareUpdate(std::string_view target,
                     VersionNumber running) const noexcept;
};
