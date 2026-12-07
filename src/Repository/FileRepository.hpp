// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "AvailableFile.hpp"
#include "util/VersionNumber.hxx"

#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * The largest package file an index may announce; protects the
 * storage of small devices from a broken or hostile index.
 */
constexpr uint_least64_t MAX_SOFTWARE_PACKAGE_SIZE = 512 * 1024 * 1024;

/**
 * A package file of a release, for builds which install it.  All
 * fields were validated by the parser.
 */
struct SoftwarePackage {
  /** Absolute http(s) URI of the package file. */
  std::string uri;

  /** The exact size in bytes, at most #MAX_SOFTWARE_PACKAGE_SIZE. */
  uint_least64_t size;

  std::array<std::byte, 32> sha256;
};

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

  /**
   * Where this entry was announced: empty for the main repository,
   * else the URL of the user repository.  Set by the caller after
   * parsing, never from the index itself, so a user repository cannot
   * pass for the main one.
   */
  std::string source;

  /**
   * The CPU the package is built for ("x86_64", "aarch64", "armhf");
   * empty if the entry applies to all builds of the target.
   */
  std::string architecture;

  /** Not set for an entry which only announces the release. */
  std::optional<SoftwarePackage> package;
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
   * Find the newest release for the given build target and CPU.  Of
   * two entries with the same version, the first one wins, so add the
   * main repository's entries first.
   *
   * @return the record, or nullptr if no release for this target is
   * newer than @a running
   */
  [[gnu::pure]]
  const SoftwareRecord *
  FindSoftwareUpdate(std::string_view target, std::string_view architecture,
                     VersionNumber running) const noexcept;
};
