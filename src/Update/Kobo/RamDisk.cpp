// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "RamDisk.hpp"
#include "LogFile.hpp"
#include "lib/fmt/SystemError.hxx"

#include <fmt/format.h>

#include <cstring>

#include <errno.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

KoboRamDisk::KoboRamDisk(const char *_path, std::size_t size)
  :path(_path)
{
  /* a directory left by a crash is fine */
  if (mkdir(path, 0700) < 0 && errno != EEXIST)
    throw FmtErrno("Failed to create {}", path);

  const auto options = fmt::format("size={},mode=0700", size);
  if (mount("none", path, "tmpfs", MS_NODEV|MS_NOSUID,
            options.c_str()) < 0)
    throw FmtErrno("Failed to mount {}", path);
}

KoboRamDisk::~KoboRamDisk() noexcept
{
  /* a destructor cannot throw; a leftover tmpfs only costs RAM until
     the next reboot */
  if (umount2(path, MNT_DETACH) < 0)
    LogFormat("Failed to unmount %s: %s", path, strerror(errno));
  else
    rmdir(path);
}
