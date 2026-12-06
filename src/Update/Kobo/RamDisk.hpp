// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstddef>

/**
 * A tmpfs mounted at a directory it creates, for unpacking the
 * program of a package: the Kobo's /tmp is too small, and the data
 * partition may be mounted "noexec".  Needs root, which XCSoar is on
 * the Kobo.
 */
class KoboRamDisk {
  const char *const path;

public:
  /**
   * Throws on error.
   *
   * @param path the mount point; a string literal
   * @param size the maximum size in bytes
   */
  KoboRamDisk(const char *path, std::size_t size);
  ~KoboRamDisk() noexcept;

  KoboRamDisk(const KoboRamDisk &) = delete;
  KoboRamDisk &operator=(const KoboRamDisk &) = delete;
};
