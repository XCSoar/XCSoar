// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DataFileLayout.hpp"
#include "DataLayoutMigration.hpp"
#include "DeviceFile.hpp"
#include "LocalPath.hpp"
#include "Profile/Current.hpp"
#include "Profile/File.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Map.hpp"
#include "Profile/Profile.hpp"
#include "Repository/FileType.hpp"
#include "Session/SessionState.hpp"
#include "io/FileOutputStream.hxx"
#include "io/OutputStream.hxx"
#include "system/FileUtil.hpp"
#include "TestUtil.hpp"
#include "util/ScopeExit.hxx"
#include "util/SpanCast.hxx"
#include "util/StringAPI.hxx"

#include <string_view>

#include <cstdio>
#include <stdlib.h>
#include <sys/stat.h>

static bool
WriteTextFile(Path path, const char *content) noexcept
{
  FileOutputStream out(path, FileOutputStream::Mode::CREATE);
  out.Write(AsBytes(std::string_view(content)));
  out.Commit();
  return true;
}

static void
TestMigratesFilesAndAllProfiles()
{
  char template_path[] = "/tmp/xcsoar-migrate-XXXXXX";
  ok1(mkdtemp(template_path) != nullptr);
  AtScopeExit(&template_path) { Directory::Remove(Path(template_path)); };

  const Path data_path(template_path);
  SetSingleDataPath(data_path);

  ok1(WriteTextFile(AllocatedPath::Build(data_path, Path("terrain.xcm")),
                    "dummy"));
  ok1(WriteTextFile(AllocatedPath::Build(data_path, Path("plane.xcp")),
                    "plane"));
  ok1(WriteTextFile(AllocatedPath::Build(data_path, Path("repository")),
                    "name=test\n"));
  ok1(WriteTextFile(AllocatedPath::Build(data_path, Path("notams.json")),
                    "{}\n"));
  /* the device file of XCSoar 7.47 is not one of the named device
     files; Profile::Load() moves its startup mode to the session
     file */
  ok1(WriteTextFile(AllocatedPath::Build(data_path, Path("device.xcd")),
                    "StartupMode=\"1\"\n"));

  const auto default_prf =
    AllocatedPath::Build(data_path, Path("default.prf"));
  const auto competition_prf =
    AllocatedPath::Build(data_path, Path("competition.prf"));
  ok1(WriteTextFile(default_prf,
                    "MapFile=%LOCAL_PATH%\\terrain.xcm\n"
                    "PlanePath=%LOCAL_PATH%\\plane.xcp\n"));
  ok1(WriteTextFile(competition_prf,
                    "MapFile=%LOCAL_PATH%\\terrain.xcm\n"
                    "PlanePath=%LOCAL_PATH%\\plane.xcp\n"));

  /* like LoadProfile() in Startup.cpp: the profile path may already
     be selected, but the migration runs BEFORE Profile::Load() - the
     in-memory map is still empty at that point */
  Profile::SetFiles(default_prf);

  MigrateDataLayoutToSubdirs();
  ok1(File::Exists(AllocatedPath::Build(data_path, Path("device.xcd"))));
  ok1(!File::Exists(LocalPath("devices/device.xcd")));
  /* restoring a backup asks the same question */
  ok1(DataFileLayout::GetLayoutSubdirForDataFile(Path("device.xcd")) ==
      nullptr);

  Profile::Load();
  /* the startup mode has moved on to the session file */
  ok1(Session::GetStartupMode(Session::Settings()) == StartupMode::FLY);
  ok1(!DeviceFile::Map().Exists("StartupMode"));

  const auto map_path =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("maps")),
                         Path("terrain.xcm"));
  ok1(File::Exists(map_path));
  ok1(!File::Exists(AllocatedPath::Build(data_path, Path("terrain.xcm"))));

  const auto active_map = Profile::GetPath(ProfileKeys::MapFile);
  ok1(active_map != nullptr);
  ok1(StringFind(active_map.c_str(), "maps") != nullptr);

  std::string raw_active_map;
  ok1(Profile::Get(ProfileKeys::MapFile, raw_active_map));
  ok1(StringFind(raw_active_map.c_str(), "maps") != nullptr);

  const auto active_plane = Profile::GetPath("PlanePath");
  ok1(active_plane != nullptr);
  ok1(StringFind(active_plane.c_str(), "profiles") == nullptr);
  ok1(StringFind(active_plane.c_str(), "planes") != nullptr);

  std::string raw_active_plane;
  ok1(Profile::Get("PlanePath", raw_active_plane));
  ok1(StringFind(raw_active_plane.c_str(), "profiles") == nullptr);
  ok1(StringFind(raw_active_plane.c_str(), "planes") != nullptr);

  ok1(Profile::GetPath() != nullptr);
  ok1(StringFind(Profile::GetPath().c_str(), "profiles") != nullptr);

  /* the selected profile is now updated directly on disk as well (it
     used to be skipped in favour of the in-memory map, which is not
     loaded yet at migration time); loading it has then moved the map
     to its region file */
  const auto moved_default_prf =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("profiles")),
                         Path("default.prf"));
  ok1(!File::Exists(default_prf));

  ok1(File::Exists(moved_default_prf));
  ProfileMap default_map;
  Profile::LoadFile(default_map, LocalPath("regions/default.xcr"));
  std::string raw_default_map;
  ok1(default_map.Get(ProfileKeys::MapFile, raw_default_map));
  ok1(StringFind(raw_default_map.c_str(), "maps") != nullptr);

  const auto moved_competition_prf =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("profiles")),
                         Path("competition.prf"));
  ok1(File::Exists(moved_competition_prf));
  ok1(!File::Exists(competition_prf));

  ProfileMap competition_map;
  Profile::LoadFile(competition_map, moved_competition_prf);
  std::string raw_map_path;
  ok1(competition_map.Get(ProfileKeys::MapFile, raw_map_path));
  ok1(StringFind(raw_map_path.c_str(), "maps") != nullptr);

  const auto resolved = competition_map.GetPath(ProfileKeys::MapFile);
  ok1(resolved != nullptr);
  ok1(File::Exists(resolved));
  ok1(StringFind(resolved.c_str(), "maps") != nullptr);

  ok1(File::Exists(LocalPath(".xcsoar-subdir-layout-v1")));
  ok1(File::Exists(AllocatedPath::Build(AllocatedPath::Build(data_path,
                                                             Path("cache")),
                                        Path("repository"))));
  ok1(!File::Exists(AllocatedPath::Build(data_path, Path("repository"))));
  ok1(File::Exists(AllocatedPath::Build(AllocatedPath::Build(data_path,
                                                             Path("cache")),
                                        Path("notams.json"))));
  ok1(!File::Exists(AllocatedPath::Build(data_path, Path("notams.json"))));
  ok1(File::Exists(AllocatedPath::Build(AllocatedPath::Build(data_path,
                                                             Path("profiles")),
                                        Path("default.prf"))));
  ok1(File::Exists(AllocatedPath::Build(AllocatedPath::Build(data_path,
                                                             Path("planes")),
                                        Path("plane.xcp"))));
  ok1(!File::Exists(AllocatedPath::Build(data_path, Path("plane.xcp"))));
}

static void
TestMovesPlanesOutOfProfiles()
{
  char template_path[] = "/tmp/xcsoar-migrate-planes-XXXXXX";
  ok1(mkdtemp(template_path) != nullptr);
  AtScopeExit(&template_path) { Directory::Remove(Path(template_path)); };

  const Path data_path(template_path);
  SetSingleDataPath(data_path);

  ok1(WriteTextFile(LocalPath(".xcsoar-subdir-layout-v1"), ""));

  const auto old_dir =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("profiles")),
                         Path("planes"));
  Directory::CreateRecursive(old_dir);
  ok1(WriteTextFile(AllocatedPath::Build(old_dir, Path("plane.xcp")),
                    "plane"));

  const auto default_prf =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("profiles")),
                         Path("default.prf"));
  ok1(WriteTextFile(default_prf,
                    "PlanePath=%LOCAL_PATH%\\profiles\\planes\\plane.xcp\n"));

  Profile::SetFiles(default_prf);

  MigrateDataLayoutToSubdirs();

  Profile::Load();

  const auto new_plane =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("planes")),
                         Path("plane.xcp"));
  ok1(File::Exists(new_plane));
  ok1(!File::Exists(AllocatedPath::Build(old_dir, Path("plane.xcp"))));

  const auto active_plane = Profile::GetPath("PlanePath");
  ok1(active_plane != nullptr);
  ok1(StringFind(active_plane.c_str(), "planes") != nullptr);
  ok1(StringFind(active_plane.c_str(), "profiles") == nullptr);
}

static void
TestRewritesPlanePathWhenAlreadyMoved()
{
  char template_path[] = "/tmp/xcsoar-migrate-plane-retry-XXXXXX";
  ok1(mkdtemp(template_path) != nullptr);
  AtScopeExit(&template_path) { Directory::Remove(Path(template_path)); };

  const Path data_path(template_path);
  SetSingleDataPath(data_path);

  ok1(WriteTextFile(LocalPath(".xcsoar-subdir-layout-v1"), ""));

  const auto planes = AllocatedPath::Build(data_path, Path("planes"));
  Directory::CreateRecursive(planes);
  ok1(WriteTextFile(AllocatedPath::Build(planes, Path("plane.xcp")),
                    "plane"));

  const auto default_prf =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("profiles")),
                         Path("default.prf"));
  Directory::CreateRecursive(default_prf.GetParent());
  ok1(WriteTextFile(default_prf,
                    "PlanePath=%LOCAL_PATH%\\profiles\\planes\\plane.xcp\n"));

  Profile::SetFiles(default_prf);

  MigrateDataLayoutToSubdirs();

  Profile::Load();

  const auto active_plane = Profile::GetPath("PlanePath");
  ok1(active_plane != nullptr);
  ok1(StringFind(active_plane.c_str(), "planes") != nullptr);
  ok1(StringFind(active_plane.c_str(), "profiles") == nullptr);
}

/**
 * The plane goes with the device file now: its path is rewritten
 * there, too.
 */
static void
TestRewritesPlanePathInDeviceFile()
{
  char template_path[] = "/tmp/xcsoar-migrate-device-XXXXXX";
  ok1(mkdtemp(template_path) != nullptr);
  AtScopeExit(&template_path) { Directory::Remove(Path(template_path)); };

  const Path data_path(template_path);
  SetSingleDataPath(data_path);

  ok1(WriteTextFile(LocalPath(".xcsoar-subdir-layout-v1"), ""));

  const auto old_dir =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("profiles")),
                         Path("planes"));
  Directory::CreateRecursive(old_dir);
  ok1(WriteTextFile(AllocatedPath::Build(old_dir, Path("plane.xcp")),
                    "plane"));

  const auto default_prf =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("profiles")),
                         Path("default.prf"));
  ok1(WriteTextFile(default_prf, "InfoBoxGeometry=\"3\"\n"));

  const auto device_file =
    AllocatedPath::Build(AllocatedPath::Build(data_path, Path("devices")),
                         Path("default.xcd"));
  Directory::CreateRecursive(device_file.GetParent());
  ok1(WriteTextFile(device_file,
                    "PlanePath=%LOCAL_PATH%\\profiles\\planes\\plane.xcp\n"));

  Profile::Clear();
  Profile::SetFiles(default_prf);

  MigrateDataLayoutToSubdirs();

  ProfileMap device;
  Profile::LoadFile(device, device_file);
  /* as written: GetPath() would find the moved plane by its name */
  const char *plane = device.Get("PlanePath");
  ok1(plane != nullptr);
  ok1(plane != nullptr && StringFind(plane, "profiles") == nullptr);

  Profile::Load();
  ok1(Profile::GetPathIsEqual("PlanePath",
                              AllocatedPath::Build(
                                AllocatedPath::Build(data_path,
                                                     Path("planes")),
                                Path("plane.xcp"))));
  Profile::Clear();
}

static void
TestDoesNotWriteMarkerWhenAllMovesFail()
{
  char template_path[] = "/tmp/xcsoar-migrate-fail-XXXXXX";
  ok1(mkdtemp(template_path) != nullptr);
  AtScopeExit(&template_path) { Directory::Remove(Path(template_path)); };

  const Path data_path(template_path);
  SetSingleDataPath(data_path);

  ok1(WriteTextFile(AllocatedPath::Build(data_path, Path("terrain.xcm")),
                    "dummy"));

  const auto default_prf =
    AllocatedPath::Build(data_path, Path("default.prf"));
  ok1(WriteTextFile(default_prf,
                    "MapFile=%LOCAL_PATH%\\terrain.xcm\n"));

  Profile::SetFiles(default_prf);

  ok1(WriteTextFile(AllocatedPath::Build(data_path, Path("maps")),
                    "not a directory"));
  ok1(WriteTextFile(AllocatedPath::Build(data_path, Path("profiles")),
                    "not a directory"));

  MigrateDataLayoutToSubdirs();

  Profile::Load();

  ok1(!File::Exists(LocalPath(".xcsoar-subdir-layout-v1")));
  ok1(File::Exists(AllocatedPath::Build(data_path, Path("terrain.xcm"))));
}

int
main()
{
  plan_tests(69 + 8);
  TestMigratesFilesAndAllProfiles();
  TestMovesPlanesOutOfProfiles();
  TestRewritesPlanePathWhenAlreadyMoved();
  TestRewritesPlanePathInDeviceFile();
  TestDoesNotWriteMarkerWhenAllMovesFail();
  return exit_status();
}
