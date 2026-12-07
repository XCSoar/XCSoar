// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "AppImage.hpp"

#include <cstdlib>
#include <string_view>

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

std::optional<VersionNumber>
ParseAppImageFileName(std::string_view name,
                      std::string_view architecture) noexcept
{
  constexpr std::string_view prefix = "XCSoar-", suffix = ".AppImage";
  if (!name.starts_with(prefix) || !name.ends_with(suffix))
    return std::nullopt;

  name.remove_prefix(prefix.size());
  name.remove_suffix(suffix.size());

  if (!name.ends_with(architecture) ||
      name.size() <= architecture.size() ||
      name[name.size() - architecture.size() - 1] != '-')
    return std::nullopt;

  name.remove_suffix(architecture.size() + 1);
  return VersionNumber::Parse(name);
}
