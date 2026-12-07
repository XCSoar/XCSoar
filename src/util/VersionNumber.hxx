// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "StaticString.hxx"
#include "IterableSplitString.hxx"
#include "NumberParser.hxx"

#include <cstdlib>
#include <optional>

/**
 * @brief Convert a string to a version number and compare it to other version number
 */
struct VersionNumber
{
  unsigned int major;
  unsigned int minor;
  unsigned int patch;

  /**
   * Parse a release version: two or three unsigned decimal
   * components.  Unlike the constructor, which ignores anything it
   * does not understand, this is meant for untrusted input such as a
   * remote index.
   *
   * @return std::nullopt for anything else (suffixes, missing or
   * extra components, overflow)
   */
  [[gnu::pure]]
  static std::optional<VersionNumber>
  Parse(std::string_view value) noexcept
  {
    unsigned parts[3]{};
    std::size_t n = 0;

    for (const std::string_view part : IterableSplitString(value, '.')) {
      if (n == std::size(parts) || !ParseIntegerTo(part, parts[n]))
        return std::nullopt;

      ++n;
    }

    if (n < 2)
      return std::nullopt;

    return VersionNumber(parts[0], parts[1], parts[2]);
  }

  VersionNumber(const std::string_view str)
  {
    major = 0;
    minor = 0;
    patch = 0;

    const char *p = str.data();
    major = std::strtoul(p, const_cast<char **>(&p), 10);
    if (*p == '.')
    {
      ++p;
      minor = std::strtoul(p, const_cast<char **>(&p), 10);
      if (*p == '.')
      {
        ++p;
        patch = std::strtoul(p, const_cast<char **>(&p), 10);
      }
    }
  }

  constexpr VersionNumber(unsigned int major, unsigned int minor,
                          unsigned int patch = 0)
      /* braces: musl's <sys/sysmacros.h> defines major() and
         minor() macros */
      : major{major}, minor{minor}, patch{patch}
  {
  }

  /**
   * @brief Convert the version number to a string.
   * @param include_patch If true, include the patch version ("1.2.3", otherwise "1.2").
   */
  StaticString<16>
  toString(bool include_patch = true) const
  {
    StaticString<16> result;
    if (include_patch)
      result.Format("%u.%u.%u", major, minor, patch);
    else
      result.Format("%u.%u", major, minor);
    return result;
  }

  constexpr bool
  operator==(const VersionNumber &other) const
  {
    return major == other.major &&
           minor == other.minor &&
           patch == other.patch;
  }

  constexpr bool
  operator<(const VersionNumber &other) const
  {
    if (major < other.major)
      return true;
    if (major > other.major)
      return false;
    if (minor < other.minor)
      return true;
    if (minor > other.minor)
      return false;
    if (patch < other.patch)
      return true;
    if (patch > other.patch)
      return false;
    return false;
  }

  constexpr bool
  operator!=(const VersionNumber &other) const
  {
    return !(*this == other);
  }

  constexpr bool
  operator>(const VersionNumber &other) const
  {
    return other < *this;
  }

  constexpr bool
  operator<=(const VersionNumber &other) const
  {
    return !(other < *this);
  }

  constexpr bool
  operator>=(const VersionNumber &other) const
  {
    return !(*this < other);
  }

  constexpr unsigned int
  getMajor() const
  {
    return major;
  }

  constexpr unsigned int
  getMinor() const
  {
    return minor;
  }

  constexpr unsigned int
  getPatch() const
  {
    return patch;
  }
};
