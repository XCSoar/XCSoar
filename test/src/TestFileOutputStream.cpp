// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestUtil.hpp"
#include "io/FileOutputStream.hxx"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "util/SpanCast.hxx"
#include "util/StringAPI.hxx"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/syscall.h>

static bool fail_link, fail_rename;

/* These override the C library functions used by
   FileOutputStream::Commit(), to let them fail on request. */

extern "C" int
linkat(int old_fd, const char *old_path, int new_fd, const char *new_path,
       int flags) noexcept
{
  if (fail_link) {
    errno = EIO;
    return -1;
  }

  return syscall(SYS_linkat, old_fd, old_path, new_fd, new_path, flags);
}

extern "C" int
renameat(int old_fd, const char *old_path, int new_fd,
         const char *new_path) noexcept
{
  if (fail_rename) {
    errno = EIO;
    return -1;
  }

  return syscall(SYS_renameat2, old_fd, old_path, new_fd, new_path, 0);
}
#endif

static bool
WriteRaw(Path path, std::string_view text) noexcept
{
  const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return false;

  const auto nbytes   = write(fd, text.data(), text.size());
  const bool complete = nbytes == static_cast<ssize_t>(text.size());
  return close(fd) == 0 && complete;
}

static bool
ReadEquals(Path path, const char *expected) noexcept
{
  char buffer[64];
  return File::ReadString(path, buffer, sizeof(buffer)) &&
         StringIsEqual(buffer, expected);
}

static bool
Replace(Path path, std::string_view text, FileOutputStream::Mode mode) noexcept
{
  try {
    FileOutputStream file(path, mode);
    file.Write(AsBytes(text));
    file.Commit();
    return true;
  } catch (...) {
    return false;
  }
}

/**
 * Removes the directory even when a test left it non-writable.
 */
class TempDirectory
{
  AllocatedPath path;

public:
  TempDirectory() noexcept
  {
    char tmpl[] = "/tmp/xcsoar-fos-XXXXXX";
    if (mkdtemp(tmpl) != nullptr) path = Path(tmpl);
  }

  ~TempDirectory() noexcept
  {
    if (path == nullptr) return;

    chmod(path.c_str(), 0700);
    File::Delete(AllocatedPath::Build(path, "data.txt"));
    File::Delete(AllocatedPath::Build(path, "data.txt.tmp"));
    rmdir(path.c_str());
  }

  bool IsDefined() const noexcept
  {
    return path != nullptr;
  }

  Path Get() const noexcept
  {
    return path;
  }
};

static void
TestCommit(Path dir)
{
  const auto path = AllocatedPath::Build(dir, "data.txt");
  ok1(WriteRaw(path, "original"));
  ok1(Replace(path, "committed", FileOutputStream::Mode::CREATE));
  ok1(ReadEquals(path, "committed"));
  ok1(!File::Exists(path + ".tmp"));
}

static void
TestCancel(Path dir)
{
  const auto path = AllocatedPath::Build(dir, "data.txt");
  ok1(WriteRaw(path, "original"));

  bool threw = false;
  try {
    FileOutputStream file(path);
    file.Write(AsBytes(std::string_view{"discarded"}));
  } catch (...) {
    threw = true;
  }

  ok1(!threw);
  ok1(ReadEquals(path, "original"));
  ok1(!File::Exists(path + ".tmp"));
}

static void
TestCreateVisible(Path dir)
{
  const auto path = AllocatedPath::Build(dir, "data.txt");
  ok1(WriteRaw(path, "original"));
  ok1(Replace(path, "visible", FileOutputStream::Mode::CREATE_VISIBLE));
  ok1(ReadEquals(path, "visible"));
}

static void
TestUnwritableDirectory(Path dir)
{
  /* Five results: two setup writes, the exception, and both files. */
  if (geteuid() == 0) {
    skip(5, 1, "root ignores directory write permission");
    return;
  }

  const auto path = AllocatedPath::Build(dir, "data.txt");
  const auto tmp  = path + ".tmp";
  ok1(WriteRaw(path, "original"));
  ok1(WriteRaw(tmp, "stale"));

  if (chmod(dir.c_str(), 0555) != 0) {
    skip(3, 0, "chmod failed");
    return;
  }

  struct Restore
  {
    Path directory;
    ~Restore() noexcept
    {
      chmod(directory.c_str(), 0700);
    }
  } restore{dir};

  bool threw = false;
  try {
    FileOutputStream file(path);
    file.Write(AsBytes(std::string_view{"lost"}));
    file.Commit();
  } catch (...) {
    threw = true;
  }

  ok1(threw);
  ok1(ReadEquals(path, "original"));
  ok1(ReadEquals(tmp, "stale"));
}

#ifdef __linux__

static void
TestFailedCommit(Path dir)
{
  const auto path = AllocatedPath::Build(dir, "data.txt");
  const auto staging = AllocatedPath::Build(dir, ".xcsoar-commit-0.tmp");
  ok1(WriteRaw(path, "original"));

  /* the anonymous file cannot be linked; without O_TMPFILE support,
     the named temporary file cannot be renamed */
  fail_link = fail_rename = true;
  ok1(!Replace(path, "lost", FileOutputStream::Mode::CREATE));
  ok1(ReadEquals(path, "original"));

  /* linked, but the destination cannot be replaced */
  fail_link = false;
  ok1(!Replace(path, "lost", FileOutputStream::Mode::CREATE));
  ok1(ReadEquals(path, "original"));
  ok1(!File::Exists(staging));
  ok1(!File::Exists(path + ".tmp"));
  fail_rename = false;

  /* a file which already has the staging name is left alone */
  ok1(WriteRaw(staging, "other"));
  ok1(Replace(path, "committed", FileOutputStream::Mode::CREATE));
  ok1(ReadEquals(path, "committed"));
  ok1(ReadEquals(staging, "other"));
  File::Delete(staging);
}

#endif

int
main()
{
#ifdef __linux__
  constexpr unsigned N_TESTS = 27;
#else
  constexpr unsigned N_TESTS = 16;
#endif
  plan_tests(N_TESTS);

  TempDirectory dir;
  if (!dir.IsDefined()) {
    skip(N_TESTS, 0, "mkdtemp failed");
    return exit_status();
  }

  TestCommit(dir.Get());
  TestCancel(dir.Get());
  TestCreateVisible(dir.Get());
#ifdef __linux__
  TestFailedCommit(dir.Get());
#endif
  TestUnwritableDirectory(dir.Get());
  return exit_status();
}
