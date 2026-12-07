// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "AppImage.hpp"

#include <cstdlib>

#include <sys/stat.h>
#include <unistd.h>

AllocatedPath
FindReplaceableAppImage() noexcept
{
  const char *value = std::getenv("APPIMAGE");
  if (value == nullptr || *value != '/')
    return nullptr;

  const Path path{value};
  struct stat st;
  if (stat(path.c_str(), &st) < 0 || !S_ISREG(st.st_mode) ||
      st.st_uid != getuid())
    return nullptr;

  const auto directory = path.GetParent();
  if (directory == nullptr || access(directory.c_str(), W_OK) < 0)
    return nullptr;

  return AllocatedPath{path};
}
