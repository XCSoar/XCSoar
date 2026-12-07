// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Version.hpp"
#include "system/Error.hxx"
#include "system/Path.hpp"
#include "system/Process.hpp"

#include <stdexcept>
#include <string_view>

#include <sys/stat.h>

using namespace std::chrono_literals;

VersionNumber
ReadXCSoarVersion(Path program)
{
  if (chmod(program.c_str(), 0755) < 0)
    throw MakeErrno("Failed to make XCSoar executable");

  /* starting an AppImage mounts it, which takes a moment on slow
     storage */
  const char *const argv[]{program.c_str(), "-version", nullptr};
  const auto output = RunReadOutput(argv, 30s, 256);

  /* "xcsoar (XCSoar) 7.48-Linux", see PrintStandardVersion() */
  constexpr std::string_view prefix = "xcsoar (XCSoar) ";
  std::string_view line{output};
  line = line.substr(0, line.find('\n'));
  if (!line.starts_with(prefix))
    throw std::runtime_error{"Not an XCSoar program"};

  line.remove_prefix(prefix.size());
  const auto version = VersionNumber::Parse(line.substr(0, line.find('-')));
  if (!version)
    throw std::runtime_error{"Unknown XCSoar version"};

  return *version;
}
