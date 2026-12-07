// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "system/Process.hpp"
#include "system/Path.hpp"
#include "Update/Version.hpp"
#include "TestUtil.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <system_error>

#include <unistd.h>

using namespace std::chrono_literals;

static bool
Throws(const char *const*argv, std::chrono::steady_clock::duration timeout)
{
  try {
    RunReadOutput(argv, timeout, 100);
    return false;
  } catch (const std::runtime_error &) {
    return true;
  }
}

/**
 * Run ReadXCSoarVersion() on a script which prints @a output.
 *
 * @return the version, or std::nullopt if it threw
 */
static std::optional<VersionNumber>
ReadVersion(const char *output)
{
  char path[] = "/tmp/TestProcess.XXXXXX";
  const int fd = mkstemp(path);
  if (fd < 0)
    return std::nullopt;

  FILE *file = fdopen(fd, "w");
  fprintf(file, "#!/bin/sh\nprintf '%s'\n", output);
  fclose(file);

  std::optional<VersionNumber> version;
  try {
    version = ReadXCSoarVersion(Path{path});
  } catch (const std::runtime_error &) {
  }

  unlink(path);
  return version;
}

int
main()
{
  plan_tests(7 + 4);

  const char *const echo[]{"/bin/sh", "-c", "echo hello", nullptr};
  ok1(RunReadOutput(echo, 10s, 100) == "hello\n");

  /* the rest of a long output is read, but not kept */
  const char *const yes[]{"/bin/sh", "-c", "head -c 100000 /dev/zero",
                          nullptr};
  ok1(RunReadOutput(yes, 10s, 10).size() == 10);

  const char *const fail[]{"/bin/sh", "-c", "exit 3", nullptr};
  ok1(Throws(fail, 10s));

  const char *const sleep[]{"/bin/sh", "-c", "sleep 10", nullptr};
  ok1(Throws(sleep, 100ms));

  /* closing the output does not end the wait for the program */
  const char *const hang[]{"/bin/sh", "-c", "exec >&-; sleep 10",
                           nullptr};
  ok1(Throws(hang, 200ms));

  const char *const missing[]{"/nonexistent", nullptr};
  ok1(Throws(missing, 10s));

  /* the reason why it could not be started */
  try {
    RunReadOutput(missing, 10s, 100);
    ok1(false);
  } catch (const std::system_error &e) {
    ok1(e.code().value() == ENOENT);
  }

  /* see PrintStandardVersion() */
  ok1(ReadVersion("xcsoar (XCSoar) 7.48-Linux\\n") == VersionNumber(7, 48));
  ok1(ReadVersion("xcsoar (XCSoar) 7.48.1\\nmore\\n") ==
      VersionNumber(7, 48, 1));
  ok1(!ReadVersion("something else 7.48\\n"));
  ok1(!ReadVersion("xcsoar (XCSoar) 7.48rc1-Linux\\n"));

  return exit_status();
}
