// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#ifdef HAVE_POSIX

#include <chrono>
#include <cstddef>
#include <string>

/**
 * Launch a child process but don't wait for it to exit.
 */
bool
Start(const char *const*argv) noexcept;

template<typename... Args>
static inline bool
Start(const char *path, Args... args) noexcept
{
  const char *const argv[]{path, args..., nullptr};
  return Start(argv);
}

/**
 * Launch a child process and wait for it to exit.
 */
bool
Run(const char *const*argv) noexcept;

template<typename... Args>
static inline bool
Run(const char *path, Args... args) noexcept
{
  const char *const argv[]{path, args..., nullptr};
  return Run(argv);
}

/**
 * Launch a child process, wait for it to exit and return what it has
 * written to standard output.
 *
 * Throws if it cannot be started, if it fails (non-zero exit status or
 * a signal), or if it is still running after @a timeout; then it is
 * killed.
 *
 * @param max_size keep at most this many bytes of the output; the rest
 * is read and discarded
 */
std::string
RunReadOutput(const char *const*argv,
              std::chrono::steady_clock::duration timeout,
              std::size_t max_size);

#endif
