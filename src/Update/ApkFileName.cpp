// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ApkFileName.hpp"

std::optional<VersionNumber>
ParseApkFileName(std::string_view name) noexcept
{
  constexpr std::string_view prefix = "XCSoar-", suffix = ".apk";
  if (!name.starts_with(prefix) || !name.ends_with(suffix))
    return std::nullopt;

  name.remove_prefix(prefix.size());
  name.remove_suffix(suffix.size());
  return VersionNumber::Parse(name);
}
