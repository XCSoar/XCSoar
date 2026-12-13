// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DeviceFile.hpp"
#include "LocalPath.hpp"
#include "Profile/Map.hpp"
#include "io/FileLineReader.hpp"
#include "io/FileOutputStream.hxx"
#include "io/OutputStream.hxx"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "TestUtil.hpp"
#include "util/ScopeExit.hxx"
#include "util/SpanCast.hxx"
#include "util/StringAPI.hxx"

#include <string_view>

#include <stdlib.h>

static bool
WriteTextFile(Path path, const char *content) noexcept
try {
  FileOutputStream out(path, FileOutputStream::Mode::CREATE);
  out.Write(AsBytes(std::string_view(content)));
  out.Commit();
  return true;
} catch (...) {
  return false;
}

static bool
FileContainsLine(Path path, const char *expected)
{
  FileLineReaderA reader(path);
  char *line;
  while ((line = reader.ReadLine()) != nullptr)
    if (StringIsEqual(line, expected))
      return true;

  return false;
}

/**
 * Create a fresh data directory, choose a device file in it and
 * return its path.
 */
static AllocatedPath
SetUpDataPath(char *template_path)
{
  ok1(mkdtemp(template_path) != nullptr);
  SetSingleDataPath(Path(template_path));

  auto path = LocalPath("devices/club.xcd");
  Directory::CreateRecursive(path.GetParent());
  DeviceFile::SetPath(path);
  return path;
}

static bool
MapHas(const char *key, const char *value) noexcept
{
  return StringIsEqual(DeviceFile::Map().Get(key, ""), value);
}

static void
TestDefaultsWithoutFile()
{
  char template_path[] = "/tmp/xcsoar-state-XXXXXX";
  const auto state_path = SetUpDataPath(template_path);
  AtScopeExit(&template_path) { Directory::Remove(Path(template_path)); };

  DeviceFile::Load();
  ok1(DeviceFile::Map().begin() == DeviceFile::Map().end());

  /* nothing was modified, so Save() must not create the file */
  DeviceFile::Save();
  ok1(!File::Exists(state_path));
}

static void
TestRoundTrip()
{
  char template_path[] = "/tmp/xcsoar-state-XXXXXX";
  const auto state_path = SetUpDataPath(template_path);
  AtScopeExit(&template_path) { Directory::Remove(Path(template_path)); };

  DeviceFile::Load();
  DeviceFile::Map().Set("DisplayOrientation", "1");
  DeviceFile::Save();
  ok1(File::Exists(state_path));
  ok1(FileContainsLine(state_path, "DisplayOrientation=\"1\""));

  DeviceFile::Load();
  ok1(MapHas("DisplayOrientation", "1"));

  DeviceFile::Map().Set("DisplayOrientation", "2");
  DeviceFile::Save();
  DeviceFile::Load();
  ok1(MapHas("DisplayOrientation", "2"));

  /* already saved; deleting the file and calling Save() again must
     not resurrect it */
  ok1(File::Delete(state_path));
  DeviceFile::Save();
  ok1(!File::Exists(state_path));
}

static void
TestPreservesUnknownKeys()
{
  char template_path[] = "/tmp/xcsoar-state-XXXXXX";
  const auto state_path = SetUpDataPath(template_path);
  AtScopeExit(&template_path) { Directory::Remove(Path(template_path)); };

  ok1(WriteTextFile(state_path,
                    "FutureKey=\"hello\"\n"
                    "DisplayOrientation=\"2\"\n"));

  DeviceFile::Load();
  ok1(MapHas("DisplayOrientation", "2"));

  /* rewriting the file must keep keys this XCSoar version does not
     know about */
  DeviceFile::Map().Set("DisplayOrientation", "1");
  DeviceFile::Save();
  ok1(FileContainsLine(state_path, "FutureKey=\"hello\""));
  ok1(FileContainsLine(state_path, "DisplayOrientation=\"1\""));
}

/**
 * XCSoar 7.47 kept one "device.xcd" in the data directory.  It is
 * read as long as the chosen file does not exist, and the first save
 * moves it there.
 */
static void
TestLegacyFile()
{
  char template_path[] = "/tmp/xcsoar-state-XXXXXX";
  const auto state_path = SetUpDataPath(template_path);
  AtScopeExit(&template_path) { Directory::Remove(Path(template_path)); };

  const auto legacy_path = LocalPath("device.xcd");
  ok1(WriteTextFile(legacy_path, "StartupMode=\"1\"\n"));

  /* before a device file is chosen, at startup */
  DeviceFile::SetPath(nullptr);
  DeviceFile::Load();
  ok1(MapHas("StartupMode", "1"));
  DeviceFile::Save();
  ok1(File::Exists(legacy_path));

  DeviceFile::SetPath(state_path);
  DeviceFile::Load();
  ok1(MapHas("StartupMode", "1"));
  DeviceFile::Save();
  ok1(FileContainsLine(state_path, "StartupMode=\"1\""));
  ok1(!File::Exists(legacy_path));

  /* a leftover legacy file does not win over the chosen one */
  ok1(WriteTextFile(legacy_path, "StartupMode=\"2\"\n"));
  DeviceFile::Load();
  ok1(MapHas("StartupMode", "1"));
  DeviceFile::Save();
  ok1(File::Exists(legacy_path));
}

int
main()
{
  plan_tests(3 + 7 + 5 + 10);
  TestDefaultsWithoutFile();
  TestRoundTrip();
  TestPreservesUnknownKeys();
  TestLegacyFile();
  return exit_status();
}
