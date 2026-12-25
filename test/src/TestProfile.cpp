// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Profile/Profile.hpp"
#include "Profile/Keys.hpp"
#include "Profile/File.hpp"
#include "Profile/KeyStore.hpp"
#include "Profile/Current.hpp"
#include "Profile/PageProfile.hpp"
#include "PageSettings.hpp"
#include "Profile/Map.hpp"
#include "Profile/WeatherProfile.hpp"
#include "Profile/InfoBoxConfig.hpp"
#include "Profile/TaskProfile.hpp"
#include "Tracking/Features.hpp"
#ifdef HAVE_TRACKING
#include "Profile/TrackingProfile.hpp"
#include "Tracking/TrackingSettings.hpp"
#endif
#include "Engine/Task/TaskBehaviour.hpp"
#include "InfoBoxes/InfoBoxSettings.hpp"
#include "Weather/Settings.hpp"
#include "DeviceFile.hpp"
#include "LocalPath.hpp"
#include "Repository/FileType.hpp"
#include "Session/SessionState.hpp"
#include "io/FileLineReader.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "TestUtil.hpp"
#include "util/StringAPI.hxx"
#include "util/StaticString.hxx"
#include "util/PrintException.hxx"
#include "util/ScopeExit.hxx"
#include "Compatibility/path.h"

#include <algorithm>
#include <string>

#include <stdlib.h>

#ifdef HAVE_POSIX
#include <sys/stat.h>
#include <unistd.h>
#endif

static void
TestMap()
{
  Profile::Clear();

  {
    int value;
    ok1(!Profile::Exists("key1"));
    ok1(!Profile::Get("key1", value));
    Profile::Set("key1", 4);
    ok1(Profile::Exists("key1"));
    ok1(Profile::Get("key1", value));
    ok1(value == 4);
  }

  {
    short value;
    ok1(!Profile::Get("key2", value));
    Profile::Set("key2", 123);
    ok1(Profile::Get("key2", value));
    ok1(value == 123);
  }

  {
    unsigned value;
    ok1(!Profile::Get("key3", value));
    Profile::Set("key3", -42);
    ok1(Profile::Get("key3", value));
    ok1(value == -42u);
  }

  {
    bool value;
    ok1(!Profile::Get("key4", value));
    Profile::Set("key4", true);
    ok1(Profile::Get("key4", value));
    ok1(value);
    Profile::Set("key4", false);
    ok1(Profile::Get("key4", value));
    ok1(!value);
  }

  {
    double value;
    ok1(!Profile::Get("key5", value));
    Profile::Set("key5", 1.337);
    ok1(Profile::Get("key5", value));
    ok1(equals(value, 1.337));
  }
}

static void
TestWriter()
{
  Profile::Clear();
  Profile::Set("key1", 4);
  Profile::Set("key2", "value2");

  Profile::SaveFile(Path("output/TestProfileWriter.prf"));

  FileLineReaderA reader(Path("output/TestProfileWriter.prf"));

  unsigned count = 0;
  bool found1 = false, found2 = false;

  char *line;
  while ((line = reader.ReadLine()) != NULL) {
    if (StringIsEqual(line, "key1=\"4\""))
      found1 = true;
    if (StringIsEqual(line, "key2=\"value2\""))
      found2 = true;

    count++;
  }

  ok1(count == 2);
  ok1(found1);
  ok1(found2);
}

static void
TestReader()
{
  Profile::Clear();
  Profile::LoadFile(Path("test/data/TestProfileReader.prf"));

  {
    int value;
    ok1(Profile::Exists("key1"));
    ok1(Profile::Get("key1", value));
    ok1(value == 1);
  }

  {
    StaticString<32> value;
    ok1(Profile::Exists("key2"));
    ok1(Profile::Get("key2", value));
    ok1(value == "value");
  }

  {
    int value;
    ok1(Profile::Exists("key3"));
    ok1(Profile::Get("key3", value));
    ok1(value == 5);
  }
}

static void
TestMigration()
{
  Profile::Clear();
  Profile::LoadFile(Path("test/data/TestProfileMigration.prf"));

  /* verify old keys are not present (they are consumed by migration) */
  ok1(!Profile::Exists("WPFile"));
  ok1(!Profile::Exists("AdditionalWPFile"));
  ok1(!Profile::Exists("AirspaceFile"));
  ok1(!Profile::Exists("AdditionalAirspaceFile"));
  ok1(!Profile::Exists("WatchedWPFile"));

  /* verify migrated waypoint list has primary file first */
  {
    StaticString<256> value;
    ok1(Profile::Get(ProfileKeys::WaypointFileList, value));
    ok1(value == "/path/to/main_waypoints.cup|/path/to/extra_waypoints.cup");
  }

  /* verify migrated airspace list has primary file first */
  {
    StaticString<256> value;
    ok1(Profile::Get(ProfileKeys::AirspaceFileList, value));
    ok1(value == "/path/to/main_airspace.txt|/path/to/extra_airspace.txt");
  }

  /* verify migrated watched waypoint list */
  {
    StaticString<256> value;
    ok1(Profile::Get(ProfileKeys::WatchedWaypointFileList, value));
    ok1(value == "/path/to/watched.cup");
  }

  /* verify non-migrated keys are preserved */
  {
    int value;
    ok1(Profile::Get(ProfileKeys::HomeWaypoint, value));
    ok1(value == 500);
  }
}

static void
TestWeatherPageCursorRoundTrip()
{
  PageSettings settings;
  settings.SetDefaults();

  auto &edl = settings.pages[0];
  edl.overlay = PageLayout::Overlay::EDL;
  edl.edl_time = 500000;
  edl.edl_isobar = 70000;
  edl.Normalise();

  auto &xctherm = settings.pages[1];
  xctherm.overlay = PageLayout::Overlay::XCTHERM;
  xctherm.xctherm_layer = 3;
  xctherm.xctherm_time = 15;
  xctherm.Normalise();

  settings.n_pages = 3;
  auto &skysight = settings.pages[2];
  skysight = PageLayout::Default();
  skysight.overlay = PageLayout::Overlay::SKYSIGHT;
  skysight.skysight_overlay = "wind_925";
  skysight.skysight_time = 1785542400;
  skysight.Normalise();

  Profile::Clear();
  Profile::Save(Profile::map, settings);

  PageSettings loaded;
  loaded.SetDefaults();
  Profile::Load(Profile::map, loaded);

  ok1(loaded.pages[0].edl_time == edl.edl_time);
  ok1(loaded.pages[0].edl_isobar == edl.edl_isobar);
  ok1(loaded.pages[1].xctherm_layer == xctherm.xctherm_layer);
  ok1(loaded.pages[1].xctherm_time == xctherm.xctherm_time);
  ok1(loaded.pages[2].skysight_overlay == skysight.skysight_overlay);
  ok1(loaded.pages[2].skysight_time == skysight.skysight_time);
}

static constexpr Path kLifecyclePath{"output/TestProfileLifecycle.prf"};
static constexpr Path kMissingPath{"output/TestProfileLifecycleMissing.prf"};

static bool
FileContains(Path path, const char *needle) noexcept
{
  char buffer[4096];
  if (!File::ReadString(path, buffer, sizeof(buffer)))
    return false;
  return StringFind(buffer, needle) != nullptr;
}

/**
 * LocalPath() with the separator of this platform, as the file lists
 * build paths: on Windows, '/' does not separate the folder from the
 * name that Profile::GetStorePathLike() looks at.
 */
static AllocatedPath
DataFile(std::string relative) noexcept
{
  std::replace(relative.begin(), relative.end(), '/', DIR_SEPARATOR);
  return LocalPath(relative.c_str());
}

/**
 * Delete the pilot, region and device file named like this profile,
 * which loading it from before the split has created.
 */
static void
DeleteStoreFilesLike(Path profile) noexcept
{
  for (const auto type : Profile::companion_types)
    File::Delete(Profile::GetStorePathLike(profile, type));
}

static void
WriteSampleProfile(Path path)
{
  Profile::Clear();
  Profile::Set("keep", "me");
  Profile::SaveFile(path);
}

/**
 * -profile= then Save() before Load() must not wipe the file (#3190).
 */
static void
TestSaveBeforeLoad()
{
  WriteSampleProfile(kLifecyclePath);
  Profile::Clear();
  Profile::SetFiles(kLifecyclePath);

  ok1(!Profile::IsModified());

  /* even a dirty map that never came from the file must not replace
     it */
  Profile::Set("wipe", "yes");
  ok1(Profile::IsModified());
  Profile::Save();

  ok1(File::Exists(kLifecyclePath));
  ok1(FileContains(kLifecyclePath, "keep=\"me\""));
  ok1(!FileContains(kLifecyclePath, "wipe"));
}

static void
TestLoadThenSave()
{
  WriteSampleProfile(kLifecyclePath);
  Profile::Clear();
  Profile::SetFiles(kLifecyclePath);
  Profile::Load();

  ok1(!Profile::IsModified());
  ok1(Profile::Exists("keep"));

  Profile::Set("extra", "1");
  ok1(Profile::IsModified());
  Profile::Save();

  Profile::Clear();
  Profile::LoadFile(kLifecyclePath);
  ok1(Profile::Exists("keep"));
  ok1(Profile::Exists("extra"));
}

/**
 * A missing file still counts as loaded (first run).  Save() before
 * Load() must not create it; Save() after Load() and a real change
 * may.
 */
static void
TestFailedLoadThenSave()
{
  File::Delete(kMissingPath);
  Profile::Clear();
  Profile::SetFiles(kMissingPath);

  Profile::Save();
  ok1(!File::Exists(kMissingPath));

  Profile::Load();
  Profile::Save();
  ok1(!File::Exists(kMissingPath));

  Profile::Set("new", "1");
  Profile::Save();
  ok1(File::Exists(kMissingPath));

  Profile::Clear();
  Profile::LoadFile(kMissingPath);
  ok1(Profile::Exists("new"));

  File::Delete(kMissingPath);
  File::Delete(kLifecyclePath);
}

static void
TestKeyStore()
{
  using Profile::GetKeyStore;
  using Profile::Store;

  ok1(GetKeyStore("InfoBoxGeometry") == Store::PROFILE);
  ok1(GetKeyStore("PilotName") == Store::PILOT);
  ok1(GetKeyStore("SpeedUnit") == Store::PILOT);
  ok1(GetKeyStore("LoctomePassword") == Store::PILOT);
  ok1(GetKeyStore("LoctomeDeviceID") == Store::DEVICE);
  ok1(GetKeyStore("MapFile") == Store::REGION);
  ok1(GetKeyStore("HomeWaypoint") == Store::REGION);
  /* FLARMnet is the same everywhere */
  ok1(GetKeyStore("FlarmFile") == Store::PROFILE);
  ok1(GetKeyStore("PlanePath") == Store::DEVICE);
  ok1(GetKeyStore("InputFile") == Store::DEVICE);
  ok1(GetKeyStore("LastProfile") == Store::SESSION);
  ok1(!GetKeyStore("FutureKey"));

  /* the device list */
  ok1(GetKeyStore("PortPath") == Store::DEVICE);
  ok1(GetKeyStore("Port2BaudRate") == Store::DEVICE);
  ok1(GetKeyStore("DeviceA") == Store::DEVICE);
  ok1(GetKeyStore("DeviceH") == Store::DEVICE);
  ok1(GetKeyStore("SpeedIndex") == Store::DEVICE);
  ok1(GetKeyStore("Speed2Index") == Store::DEVICE);
  ok1(GetKeyStore("DeviceFile") == Store::SESSION);
  ok1(!GetKeyStore("DeviceX"));

  /* pages, InfoBox sets, airspace classes */
  ok1(GetKeyStore("Page3Layout") == Store::PROFILE);
  ok1(GetKeyStore("Page3RaspTime") == Store::SESSION);
  ok1(GetKeyStore("Page3SkySightTime") == Store::SESSION);
  ok1(GetKeyStore("CruiseMapScale") == Store::SESSION);
  ok1(GetKeyStore("AutoMc") == Store::SESSION);
  ok1(GetKeyStore("PagesDistinctZoom") == Store::PROFILE);
  ok1(GetKeyStore("InfoBoxPanel7Box0") == Store::PROFILE);
  ok1(GetKeyStore("AirspaceMode12") == Store::PROFILE);
  ok1(GetKeyStore("AirspaceFillMode") == Store::PROFILE);

  /* the session file has an in-flight value of the same name, which
     the profile key must not be confused with */
  ok1(Session::IsNativeKey("ChecklistFile"));
  ok1(GetKeyStore("ChecklistFile") == Store::DEVICE);
}

namespace {

/**
 * The stores, without a disk.
 */
struct Stores {
  ProfileMap maps[std::size_t(Profile::Store::COUNT)];

  ProfileMap &operator[](Profile::Store store) noexcept {
    return maps[std::size_t(store)];
  }

  Profile::StoreImages Images() noexcept {
    Profile::StoreImages images;
    for (std::size_t i = 0; i < images.size(); ++i)
      images[i] = {&maps[i]};
    images[std::size_t(Profile::Store::SESSION)].is_native =
      Session::IsNativeKey;
    return images;
  }

  void Load(ProfileMap &map) noexcept {
    Profile::LoadStores(map, Images());
  }

  void Sync(const ProfileMap &map) noexcept {
    Profile::SyncStores(Images(), map);
    Profile::DropMovedKeys(Images());
  }

  void SetUnmodified() noexcept {
    for (auto &i : maps)
      i.SetModified(false);
  }
};

} // namespace

static void
TestStoreMigration()
{
  using Profile::Store;

  /* a profile from before the split */
  Stores stores;
  stores[Store::PROFILE].Set("InfoBoxGeometry", "3");
  stores[Store::PROFILE].Set("InputFile", "alps.xcp");
  stores[Store::PROFILE].Set("PortPath", "/dev/ttyS0");
  stores[Store::PROFILE].Set("PilotName", "John");
  stores[Store::PROFILE].Set("LastSeenNewsVersion", "7.47");
  stores[Store::PROFILE].Set("FutureKey", "1");
  stores.SetUnmodified();

  ProfileMap map;
  stores.Load(map);
  ok1(StringIsEqual(map.Get("InputFile", ""), "alps.xcp"));

  /* the profile keeps a key until the file it moves to is written */
  ok1(!Profile::HasMovedKeys(stores.Images()));
  Profile::SyncStores(stores.Images(), map);
  ok1(stores[Store::DEVICE].Exists("InputFile"));
  ok1(stores[Store::PROFILE].Exists("InputFile"));
  ok1(Profile::HasMovedKeys(stores.Images()));

  stores.Sync(map);
  ok1(!Profile::HasMovedKeys(stores.Images()));
  ok1(!stores[Store::PROFILE].Exists("InputFile"));
  ok1(!stores[Store::PROFILE].Exists("PortPath"));
  ok1(!stores[Store::PROFILE].Exists("PilotName"));
  ok1(!stores[Store::PROFILE].Exists("LastSeenNewsVersion"));
  ok1(stores[Store::PROFILE].Exists("InfoBoxGeometry"));
  ok1(stores[Store::PROFILE].Exists("FutureKey"));
  ok1(StringIsEqual(stores[Store::DEVICE].Get("InputFile", ""), "alps.xcp"));
  ok1(stores[Store::DEVICE].Exists("PortPath"));
  ok1(!stores[Store::DEVICE].Exists("FutureKey"));
  ok1(StringIsEqual(stores[Store::PILOT].Get("PilotName", ""), "John"));
  ok1(stores[Store::SESSION].Exists("LastSeenNewsVersion"));
  ok1(stores[Store::PROFILE].IsModified());

  /* nothing left to move */
  stores.SetUnmodified();
  ProfileMap again;
  stores.Load(again);
  stores.Sync(again);
  for (const auto &i : stores.maps)
    ok1(!i.IsModified());

  /* a change dirties only the file that owns the key */
  again.Set("InputFile", "pyrenees.xcp");
  stores.Sync(again);
  ok1(stores[Store::DEVICE].IsModified());
  ok1(!stores[Store::PROFILE].IsModified());
  ok1(!stores[Store::PILOT].IsModified());
  ok1(!stores[Store::SESSION].IsModified());

  /* a removed key leaves its file */
  again.Remove("PilotName");
  stores.Sync(again);
  ok1(!stores[Store::PILOT].Exists("PilotName"));
}

static void
TestStorePrecedence()
{
  using Profile::Store;

  Stores stores;
  /* an old profile copied over a migrated one: the device file wins */
  stores[Store::PROFILE].Set("InputFile", "copied.xcp");
  stores[Store::DEVICE].Set("InputFile", "local.xcp");
  /* a key in two files that own neither: the local one wins */
  stores[Store::PROFILE].Set("PilotName", "shared");
  stores[Store::DEVICE].Set("PilotName", "local");
  /* not a profile setting */
  stores[Store::SESSION].Set("Flying", "1");
  /* XCSoar 7.47 kept it in its device file */
  stores[Store::DEVICE].Set("StartupMode", "1");
  /* written by a newer version */
  stores[Store::DEVICE].Set("FutureKey", "1");
  stores.SetUnmodified();

  ProfileMap map;
  stores.Load(map);
  ok1(StringIsEqual(map.Get("InputFile", ""), "local.xcp"));
  ok1(StringIsEqual(map.Get("PilotName", ""), "local"));
  ok1(!map.Exists("Flying"));
  ok1(map.Exists("FutureKey"));

  map.Set("FutureKey", "2");
  map.Set("AnotherFutureKey", "1");
  /* e.g. typed into a profile by hand */
  map.Set("Flying", "0");
  stores.Sync(map);
  ok1(StringIsEqual(stores[Store::SESSION].Get("Flying", ""), "1"));
  ok1(StringIsEqual(stores[Store::SESSION].Get("StartupMode", ""), "1"));
  ok1(!stores[Store::DEVICE].Exists("StartupMode"));
  ok1(StringIsEqual(stores[Store::DEVICE].Get("FutureKey", ""), "2"));
  ok1(!stores[Store::PROFILE].Exists("FutureKey"));
  ok1(stores[Store::PROFILE].Exists("AnotherFutureKey"));
  ok1(!stores[Store::DEVICE].Exists("AnotherFutureKey"));
}

/**
 * When a later version gives a key to another file, the value has to
 * follow: here "InputFile" is found in the pilot file, as if pilots had
 * owned it once.
 */
static void
TestStoreReassignedKey()
{
  using Profile::Store;

  Stores stores;
  stores[Store::PILOT].Set("InputFile", "alps.xcp");
  stores[Store::PILOT].Set("PilotName", "John");
  stores.SetUnmodified();

  ProfileMap map;
  stores.Load(map);
  ok1(StringIsEqual(map.Get("InputFile", ""), "alps.xcp"));

  stores.Sync(map);
  ok1(StringIsEqual(stores[Store::DEVICE].Get("InputFile", ""), "alps.xcp"));
  ok1(!stores[Store::PILOT].Exists("InputFile"));
  ok1(stores[Store::PILOT].Exists("PilotName"));
  ok1(stores[Store::PILOT].IsModified());
  ok1(stores[Store::DEVICE].IsModified());
}

/**
 * The same with real files: an old profile is split on the first
 * Save(), and after that a change writes only the file it belongs to.
 */
static void
TestStoreFiles()
{
  const auto profile_path = DataFile("profiles/club.prf");
  const auto pilot_path = DataFile("pilots/club.xpl");
  const auto region_path = DataFile("regions/club.xcr");
  const auto device_path = DataFile("devices/club.xcd");
  const auto session_path = LocalPath("xcsoar-session.txt");

  {
    ProfileMap old;
    old.Set("InfoBoxGeometry", "3");
    old.Set("MapFile", "alps.xcm");
    old.Set("InputFile", "ls4.xcp");
    old.Set("PilotName", "John");
    Profile::SaveFile(old, profile_path);
  }

  for (const auto type : Profile::companion_types)
    ok1(Profile::NeedsStoreFile(profile_path, type));

  Profile::Clear();
  Profile::SetFiles(profile_path);
  Session::Load();
  Profile::Load();

  ok1(Profile::IsFileInUse(pilot_path));
  ok1(Profile::IsFileInUse(region_path));
  ok1(Profile::IsFileInUse(device_path));
  ok1(!Profile::IsFileInUse(DataFile("regions/other.xcr")));
  ok1(FileContains(session_path, "LastProfile="));
  /* moved out at once, not at exit */
  ok1(!Profile::IsModified());
  ok1(File::Exists(device_path));

  Profile::Save();
  ok1(!Profile::IsModified());
  ok1(FileContains(region_path, "MapFile=\"alps.xcm\""));
  ok1(!FileContains(device_path, "MapFile"));
  ok1(FileContains(device_path, "InputFile=\"ls4.xcp\""));
  ok1(FileContains(pilot_path, "PilotName=\"John\""));
  ok1(FileContains(profile_path, "InfoBoxGeometry=\"3\""));
  ok1(!FileContains(profile_path, "MapFile"));
  ok1(!FileContains(profile_path, "PilotName"));

  /* an exported profile can be given to others, too */
  const auto export_path = LocalPath("export.prf");
  Profile::SaveFile(export_path);
  ok1(FileContains(export_path, "InfoBoxGeometry=\"3\""));
  ok1(!FileContains(export_path, "PilotName"));
  ok1(!FileContains(export_path, "MapFile"));
  File::Delete(export_path);

  for (const auto type : Profile::companion_types)
    ok1(!Profile::NeedsStoreFile(profile_path, type));

  /* the next start finds nothing to move */
  Profile::Clear();
  Session::Load();
  Profile::Load();
  ok1(!Profile::IsModified());

  /* a key of a newer version in the pilot file stays out of an
     export, as it stays out of the profile */
  {
    ProfileMap pilot;
    Profile::LoadFile(pilot, pilot_path);
    pilot.Set("FutureKey", "1");
    Profile::SaveFile(pilot, pilot_path);
  }
  Profile::Clear();
  Session::Load();
  Profile::Load();
  Profile::SaveFile(export_path);
  ok1(!FileContains(export_path, "FutureKey"));
  ok1(FileContains(export_path, "InfoBoxGeometry=\"3\""));
  File::Delete(export_path);

  /* the plane chosen at startup goes with the device file */
  Profile::Clear();
  Profile::SetStoreFile(FileType::PLANE, DataFile("planes/ls8.xcp"));
  ok1(Profile::GetChosenStoreFile(FileType::PROFILE) == nullptr);
  Session::Load();
  Profile::Load();
  Profile::SetStoreFile(FileType::PLANE, nullptr);
  ok1(Profile::GetPathIsEqual("PlanePath", DataFile("planes/ls8.xcp")));
  Profile::Save();
  ok1(FileContains(device_path, "PlanePath="));
  ok1(!FileContains(session_path, "PlanePath"));

  /* but a profile that still names its plane, as each of several
     profiles for one glider did, selects it once more */
  {
    ProfileMap old;
    old.Set("PlanePath", "duo.xcp");
    Profile::SaveFile(old, profile_path);
  }
  {
    const auto plane = Profile::GetLegacyPlanePath(profile_path);
    ok1(plane && *plane != nullptr &&
        StringIsEqual(plane->c_str(), "duo.xcp"));
  }
  Profile::Clear();
  Session::Load();
  Profile::Load();
  ok1(StringIsEqual(Profile::Get("PlanePath", ""), "duo.xcp"));
  Profile::Save();
  ok1(!FileContains(profile_path, "PlanePath"));
  ok1(!Profile::GetLegacyPlanePath(profile_path));
  ok1(StringIsEqual(Profile::Get("MapFile", ""), "alps.xcm"));
  ok1(StringIsEqual(Profile::Get("PilotName", ""), "John"));

  /* a pilot setting must not rewrite the other files */
  {
    ProfileMap marker;
    marker.Set("Untouched", "1");
    Profile::SaveFile(marker, profile_path);
  }
  ok1(File::Delete(device_path));
  ok1(File::Delete(region_path));
  Profile::Set("PilotName", "Jane");
  Profile::Save();
  ok1(FileContains(pilot_path, "PilotName=\"Jane\""));
  ok1(FileContains(profile_path, "Untouched"));
  ok1(!File::Exists(device_path));
  ok1(!File::Exists(region_path));

  /* but a profile without a file gets one, to be found at the next
     start */
  ok1(File::Delete(profile_path));
  Profile::Set("PilotName", "Joe");
  Profile::Save();
  ok1(File::Exists(profile_path));

  Profile::Clear();
}

/**
 * A backup from before the split puts a complete profile back: the
 * files named like it would override what it holds.
 */
static void
TestRestoredProfile()
{
  const auto profile_path = DataFile("profiles/old.prf");
  const auto pilot_path = DataFile("pilots/old.xpl");
  const auto region_path = DataFile("regions/old.xcr");
  const auto device_path = DataFile("devices/old.xcd");

  ProfileMap image;
  image.Set("PilotName", "newer");
  for (const Path path : {Path(pilot_path), Path(region_path),
                          Path(device_path)}) {
    Profile::SaveFile(image, path);
  }

  {
    ProfileMap old;
    old.Set("InfoBoxGeometry", "3");
    old.Set("PilotName", "John");
    old.Set("PortPath", "/dev/ttyS1");
    Profile::SaveFile(old, profile_path);
  }

  /* the device file came with the backup; the profile has nothing
     for a region file */
  const AllocatedPath restored[] = {Path(device_path)};
  const auto over =
    Profile::FindStoreFilesOverRestoredProfile(profile_path, restored);
  ok1(over.size() == 1);
  ok1(!over.empty() && over.front() == pilot_path);
  File::Delete(pilot_path);
  ok1(Profile::NeedsStoreFile(profile_path, FileType::PILOT));

  File::Delete(profile_path);
  File::Delete(region_path);
  File::Delete(device_path);
}

/**
 * A profile from before the split is opened with another pilot's
 * file: its own pilot settings go to the file named like it, not
 * into the chosen one.
 */
static void
TestLegacyKeysWithOtherFile()
{
  const auto profile_path = DataFile("profiles/mix.prf");
  const auto own_path = DataFile("pilots/mix.xpl");
  const auto other_path = DataFile("pilots/guest.xpl");
  const auto other_region_path = DataFile("regions/guest.xcr");

  {
    ProfileMap old;
    old.Set("InfoBoxGeometry", "3");
    old.Set("PilotName", "John");
    old.Set("CoPilotName", "Jim");
    Profile::SaveFile(old, profile_path);

    ProfileMap other;
    other.Set("PilotName", "Guest");
    Profile::SaveFile(other, other_path);

    ProfileMap own;
    own.Set("PilotName", "Jack");
    Profile::SaveFile(own, own_path);

    ProfileMap region;
    region.Set("MapFile", "alps.xcm");
    Profile::SaveFile(region, other_region_path);
  }

  Profile::Clear();
  Profile::SetFiles(profile_path);
  Profile::SetStoreFile(FileType::PILOT, other_path);
  Session::Load();
  Profile::Load();
  ok1(StringIsEqual(Profile::Get("PilotName", ""), "Guest"));
  ok1(StringIsEqual(Profile::Get("CoPilotName", ""), ""));
  /* with its pilot settings set aside, it is still from before the
     split: another region file is not taken over */
  ok1(Profile::IsFileInUse(DataFile("regions/mix.xcr")));
  ok1(StringIsEqual(Profile::Get("MapFile", ""), ""));
  ok1(FileContains(own_path, "CoPilotName=\"Jim\""));
  ok1(FileContains(own_path, "PilotName=\"Jack\""));

  Profile::Save();
  ok1(!FileContains(other_path, "Jim"));
  ok1(!FileContains(profile_path, "PilotName"));
  ok1(FileContains(profile_path, "InfoBoxGeometry"));

  Profile::SetStoreFile(FileType::PILOT, nullptr);
  Profile::Clear();
  DeleteStoreFilesLike(profile_path);
  File::Delete(profile_path);
  File::Delete(other_path);
  File::Delete(other_region_path);
}

/**
 * The file named like an old profile cannot be written: its pilot
 * settings stay with it and do not reach the chosen file.
 */
static void
TestLegacyKeysNotWritable()
{
  const auto profile_path = DataFile("profiles/stuck.prf");
  const auto own_path = DataFile("pilots/stuck.xpl");
  const auto other_path = DataFile("pilots/guest.xpl");

  {
    ProfileMap old;
    old.Set("PilotName", "John");
    old.Set("CoPilotName", "Jim");
    Profile::SaveFile(old, profile_path);

    ProfileMap other;
    other.Set("PilotName", "Guest");
    Profile::SaveFile(other, other_path);
  }

  Directory::CreateRecursive(own_path);

  Profile::Clear();
  Profile::SetFiles(profile_path);
  Profile::SetStoreFile(FileType::PILOT, other_path);
  Session::Load();
  Profile::Load();
  ok1(StringIsEqual(Profile::Get("PilotName", ""), "John"));

  Profile::Save();
  ok1(!FileContains(other_path, "Jim"));
  ok1(FileContains(profile_path, "CoPilotName=\"Jim\""));

  Profile::SetStoreFile(FileType::PILOT, nullptr);
  Profile::Clear();
  Directory::Remove(own_path);
  DeleteStoreFilesLike(profile_path);
  File::Delete(profile_path);
  File::Delete(other_path);
}

/**
 * The profile given as the pilot file is not written over by the
 * pilot settings, whatever its suffix.
 */
static void
TestSameFileTwice(const char *profile_name)
{
  const auto profile_path = DataFile(profile_name);

  {
    ProfileMap old;
    old.Set("InfoBoxGeometry", "3");
    old.Set("PilotName", "John");
    Profile::SaveFile(old, profile_path);
  }

  Profile::Clear();
  Profile::SetFiles(profile_path);
  Profile::SetStoreFile(FileType::PILOT, profile_path);
  Session::Load();
  Profile::Load();
  Profile::Set("PilotName", "Jack");
  Profile::Save();
  ok1(FileContains(profile_path, "InfoBoxGeometry"));

  Profile::SetStoreFile(FileType::PILOT, nullptr);
  Profile::Clear();
  DeleteStoreFilesLike(profile_path);
  File::Delete(profile_path);
}

/**
 * A profile from before the split without a plane file does not
 * take over the plane used last.
 */
static void
TestLegacyProfileWithoutPlane()
{
  const auto plane_path = DataFile("planes/other.xcp");
  const auto profile_path = DataFile("profiles/vario.prf");
  const auto flown_path = DataFile("profiles/flown.prf");

  Profile::Clear();
  Profile::SetFiles(flown_path);
  Profile::SetStoreFile(FileType::PLANE, plane_path);
  Session::Load();
  Profile::Load();
  Profile::Save();
  Profile::SetStoreFile(FileType::PLANE, nullptr);

  {
    ProfileMap old;
    old.Set("InfoBoxGeometry", "3");
    old.Set("PilotName", "John");
    Profile::SaveFile(old, profile_path);
  }

  {
    const auto plane = Profile::GetLegacyPlanePath(profile_path);
    ok1(plane && *plane == nullptr);
  }

  Profile::Clear();
  Profile::SetFiles(profile_path);
  Session::Load();
  Profile::Load();
  ok1(Profile::GetPath("PlanePath") == nullptr);
  /* also later: the plane used last belongs to another profile */
  Profile::Save();
  ok1(Profile::FindDevicePlane(DataFile("devices/vario.xcd")) ==
      Path(""));

  /* no plane chosen at startup wins over the one a profile names */
  {
    ProfileMap old;
    old.Set("PlanePath", "duo.xcp");
    old.Set("PilotName", "John");
    Profile::SaveFile(old, profile_path);
  }
  Profile::Clear();
  Profile::SetStoreFile(FileType::PLANE, Path(""));
  Session::Load();
  Profile::Load();
  Profile::SetStoreFile(FileType::PLANE, nullptr);
  ok1(Profile::GetPath("PlanePath") == nullptr);

  Profile::Clear();
  for (const Path path : {Path(profile_path), Path(flown_path)}) {
    DeleteStoreFilesLike(path);
    File::Delete(path);
  }
}

static void
WritePlane(Path path) noexcept
{
  ProfileMap plane;
  plane.Set("Registration", "D-1234");
  Profile::SaveFile(plane, path);
}

static void
LoadWithDevice(Path profile, Path device, Path plane=nullptr) noexcept
{
  Profile::Clear();
  Profile::SetFiles(profile);
  Profile::SetStoreFile(FileType::DEVICE, device);
  Profile::SetStoreFile(FileType::PLANE, plane);
  Session::Load();
  Profile::Load();
}

/**
 * The plane goes with the device file: with one profile and one
 * device file for each club glider, picking the profile picks the
 * glider.
 */
static void
TestPlaneFollowsDevice()
{
  const auto ask21 = DataFile("planes/ask21.xcp");
  const auto ls8 = DataFile("planes/ls8.xcp");
  const auto ask21_profile = DataFile("profiles/ask21.prf");
  const auto ls8_profile = DataFile("profiles/ls8.prf");
  const auto ask21_device = DataFile("devices/ask21.xcd");
  const auto ls8_device = DataFile("devices/ls8.xcd");
  WritePlane(ask21);
  WritePlane(ls8);

  /* yesterday the ASK 21 */
  LoadWithDevice(ask21_profile, ask21_device, ask21);
  Profile::Save();
  ok1(FileContains(ask21_device, "PlanePath="));
  ok1(Profile::FindDevicePlane(ask21_device) == ask21);

  /* a device file that has not flown yet takes the plane flown
     last */
  ok1(Profile::FindDevicePlane(ls8_device) == ask21);

  /* today the LS 8 */
  LoadWithDevice(ls8_profile, ls8_device);
  ok1(Profile::GetPathIsEqual("PlanePath", ask21));
  Profile::SetPath("PlanePath", ls8);
  Profile::Save();

  /* back to the ASK 21: its own plane, not the one flown last */
  LoadWithDevice(ask21_profile, ask21_device);
  ok1(Profile::GetPathIsEqual("PlanePath", ask21));

  /* without a plane on this device file, it stays without, also
     after another one was used */
  Profile::SetPath("PlanePath", nullptr);
  Profile::Save();
  LoadWithDevice(ask21_profile, ask21_device);
  ok1(Profile::GetPath("PlanePath") == nullptr);
  Profile::Save();
  LoadWithDevice(ls8_profile, ls8_device);
  ok1(Profile::GetPathIsEqual("PlanePath", ls8));
  Profile::Save();
  LoadWithDevice(ask21_profile, ask21_device);
  ok1(Profile::GetPath("PlanePath") == nullptr);
  ok1(Profile::FindDevicePlane(ask21_device) == Path(""));

  /* the plane is not written to the shareable profile */
  ok1(!FileContains(ask21_profile, "PlanePath"));

  /* a plane that is gone: the one flown last */
  LoadWithDevice(ask21_profile, ask21_device, ask21);
  Profile::Save();
  File::Delete(ls8);
  LoadWithDevice(ls8_profile, ls8_device);
  ok1(Profile::GetPathIsEqual("PlanePath", ask21));

  Profile::Clear();
  for (const Path path : {Path(ask21), Path(ask21_profile),
                          Path(ls8_profile), Path(ask21_device),
                          Path(ls8_device)})
    File::Delete(path);
}

/**
 * A profile from before the split had the default pilot settings: it
 * does not take over another pilot's file, on this start or the next.
 */
static void
TestLegacyProfileWithoutPilot()
{
  const auto profile_path = DataFile("profiles/sim.prf");
  const auto own_path = DataFile("pilots/sim.xpl");
  const auto other_path = DataFile("pilots/anna.xpl");

  {
    ProfileMap old;
    old.Set("InfoBoxGeometry", "3");
    old.Set("PortPath", "/dev/ttyS1");
    Profile::SaveFile(old, profile_path);

    ProfileMap other;
    other.Set("PilotName", "Anna");
    Profile::SaveFile(other, other_path);
  }

  ok1(Profile::NeedsStoreFile(profile_path, FileType::PILOT));

  for (unsigned start = 0; start < 2; ++start) {
    Profile::Clear();
    Profile::SetFiles(profile_path);
    Session::Load();
    Profile::Load();
    ok1(StringIsEqual(Profile::Get("PilotName", ""), ""));
    ok1(Profile::IsFileInUse(own_path));
  }

  ok1(File::Exists(own_path));

  Profile::Clear();
  DeleteStoreFilesLike(profile_path);
  File::Delete(profile_path);
  File::Delete(other_path);
}

/**
 * A pilot or device file that exists but cannot be read is not
 * written over.
 */
static void
TestUnreadableStoreFile()
{
#ifdef HAVE_POSIX
  if (geteuid() == 0) {
    skip(4, 1, "root can read any file");
    return;
  }

  const auto profile_path = DataFile("profiles/locked.prf");
  const auto pilot_path = DataFile("pilots/locked.xpl");
  const auto moved_path = DataFile("pilots/moved.xpl");
  const auto device_path = DataFile("devices/locked.xcd");
  const auto session_path = LocalPath("xcsoar-session.txt");
  const auto session_aside = LocalPath("xcsoar-session.aside");
  File::Rename(session_path, session_aside);

  {
    ProfileMap session;
    session.Set("PilotFile", "pilots/kept.xpl");
    Profile::SaveFile(session, session_path);

    ProfileMap pilot;
    pilot.Set("PilotName", "John");
    Profile::SaveFile(pilot, pilot_path);

    ProfileMap device;
    device.Set("DeviceA", "FLARM");
    Profile::SaveFile(device, device_path);
  }

  chmod(pilot_path.c_str(), 0);
  chmod(device_path.c_str(), 0);
  chmod(session_path.c_str(), 0);

  Profile::Clear();
  Profile::SetFiles(profile_path);
  Session::Load();
  Profile::Load();
  Profile::Set("PilotName", "Jack");
  Profile::Set("DeviceA", "Vega");
  Profile::Save();

  chmod(device_path.c_str(), 0644);
  ok1(FileContains(device_path, "DeviceA=\"FLARM\""));
  chmod(session_path.c_str(), 0644);
  ok1(FileContains(session_path, "pilots/kept.xpl"));
  chmod(session_path.c_str(), 0);

  /* the file manager can move it without reading it */
  File::Rename(pilot_path, moved_path);
  Profile::StoreFileMoved(pilot_path, moved_path);
  Profile::Set("PilotName", "Jill");
  Profile::Save();

  chmod(moved_path.c_str(), 0644);
  ok1(!File::Exists(pilot_path));
  ok1(FileContains(moved_path, "PilotName=\"John\""));

  File::Delete(session_path);
  File::Rename(session_aside, session_path);
  Profile::Clear();
  DeleteStoreFilesLike(profile_path);
  File::Delete(moved_path);
  File::Delete(profile_path);
#else
  skip(4, 1, "no file permissions here");
#endif
}

/**
 * The only device file is taken without asking.  The file XCSoar
 * 7.47 left in the data directory does not count as a second one.
 */
static void
TestOnlyDeviceFile()
{
  const auto device_path = DataFile("devices/panel.xcd");
  const auto legacy_path = LocalPath("device.xcd");

  ProfileMap image;
  image.Set("DeviceA", "FLARM");
  Profile::SaveFile(image, device_path);
  Profile::SaveFile(image, legacy_path);

  Profile::Clear();
  Profile::SetFiles(DataFile("profiles/solo.prf"));
  Session::Load();
  Profile::Load();
  ok1(Profile::IsFileInUse(device_path));
  ok1(!Profile::IsFileInUse(legacy_path));

  Profile::Clear();
  File::Delete(device_path);
  File::Delete(legacy_path);
}

/**
 * After a restore, nothing in memory is written over the files.
 * Must be the last test: there is no way back.
 */
static void
TestStopSaving()
{
  const auto profile_path = DataFile("profiles/kept.prf");

  Profile::Clear();
  Profile::SetFiles(profile_path);
  Session::Load();
  Profile::Load();
  Profile::Set("InfoBoxGeometry", "3");
  Profile::Save();
  ok1(FileContains(profile_path, "InfoBoxGeometry=\"3\""));

  Profile::StopSaving();
  Profile::Set("PilotName", "not written");
  Profile::Set("InfoBoxGeometry", "5");
  Profile::Save();
  ok1(FileContains(profile_path, "InfoBoxGeometry=\"3\""));
  ok1(!FileContains(DataFile("pilots/kept.xpl"), "not written"));
  ok1(Profile::IsModified());

  Profile::Clear();
}

static void
TestStorePathLike()
{
  ok1(Profile::GetStorePathLike(DataFile("profiles/club.prf"),
                                FileType::PILOT) ==
      DataFile("pilots/club.xpl"));
  ok1(Profile::ResolveFileName(Path("club"), FileType::PILOT) ==
      DataFile("pilots/club.xpl"));
  ok1(Profile::ResolveFileName(Path("ls8.xcp"), FileType::PLANE) ==
      DataFile("planes/ls8.xcp"));
  ok1(Profile::ResolveFileName(Path("/tmp/x.xcd"), FileType::DEVICE) ==
      Path("/tmp/x.xcd"));
  ok1(Profile::GetStorePathLike(DataFile("profiles/a/club.prf"),
                                FileType::REGION) ==
      DataFile("regions/a/club.xcr"));
  /* not the files of profiles/club.prf */
  ok1(Profile::GetStorePathLike(LocalPath("club.prf"),
                                FileType::DEVICE) ==
      LocalPath("club.xcd"));
  ok1(Profile::GetStorePathLike(Path("/elsewhere/club.prf"),
                                FileType::PILOT) ==
      Path("/elsewhere/club.xpl"));
  /* never the profile itself */
  ok1(Profile::GetStorePathLike(Path("/elsewhere/club.xpl"),
                                FileType::PILOT) ==
      Path("/elsewhere/club.xpl.xpl"));
}

#ifdef HAVE_HTTP

static void
TestSkySightProfileCompatibility()
{
  {
    ProfileMap map;
    WeatherSettings settings;
    settings.SetDefaults();
    ok1(settings.skysight.auto_update);

    map.Set(ProfileKeys::SkySightAutoUpdate, false);
    Profile::Load(map, settings);
    ok1(!settings.skysight.auto_update);
  }

  {
    ProfileMap map;
    map.Set(ProfileKeys::LegacySkySightEmail, "legacy@example.com");
    map.Set(ProfileKeys::LegacySkySightPassword, "legacy-password");
    map.Set(ProfileKeys::LegacySkySightRegion, "EUROPE");

    WeatherSettings settings{};
    Profile::Load(map, settings);
    ok1(settings.skysight.email == "legacy@example.com");
    ok1(settings.skysight.password == "legacy-password");
    ok1(settings.skysight.region == "EUROPE");
  }

  {
    ProfileMap map;
    map.Set(ProfileKeys::LegacySkySightEmail, "legacy@example.com");
    map.Set(ProfileKeys::LegacySkySightPassword, "legacy-password");
    map.Set(ProfileKeys::LegacySkySightRegion, "EUROPE");
    map.Set(ProfileKeys::SkySightEmail, "canonical@example.com");
    map.Set(ProfileKeys::SkySightPassword, "canonical-password");
    map.Set(ProfileKeys::SkySightRegion, "NZ");

    WeatherSettings settings{};
    Profile::Load(map, settings);
    ok1(settings.skysight.email == "canonical@example.com");
    ok1(settings.skysight.password == "canonical-password");
    ok1(settings.skysight.region == "NZ");
  }
}

#endif

static void
TestInfoBoxCustomText()
{
  /* a quotation mark or a line break cannot be stored; other
     characters, including '|', can */
  {
    InfoBoxCustomText text{};

    ok1(InfoBoxCustomText::AssignLine(text.title, "a|b\"c\n"));
    ok1(text.title == "a|bc");

    /* the same text again is not a modification */
    ok1(!InfoBoxCustomText::AssignLine(text.title, "a|bc"));

    /* a null string clears the line, like an empty one */
    ok1(InfoBoxCustomText::AssignLine(text.title, nullptr));
    ok1(text.title.empty());
  }

  /* each line is its own profile value */
  {
    ProfileMap map;

    InfoBoxSettings::Panel panel;
    panel.Clear();
    panel.contents[0] = InfoBoxFactory::e_CustomText;
    panel.text[0].title = "Page";
    panel.text[0].value = "Cruise";
    panel.text[0].comment = "one more thing";

    Profile::Save(map, panel, 7);

    ok1(map.Get("InfoBoxPanel7Title0") != nullptr &&
        StringIsEqual(map.Get("InfoBoxPanel7Title0"), "Page"));
    ok1(map.Get("InfoBoxPanel7Value0") != nullptr &&
        StringIsEqual(map.Get("InfoBoxPanel7Value0"), "Cruise"));
    ok1(map.Get("InfoBoxPanel7Comment0") != nullptr &&
        StringIsEqual(map.Get("InfoBoxPanel7Comment0"), "one more thing"));

    /* a slot without text does not add a value */
    ok1(map.Get("InfoBoxPanel7Title1") == nullptr);

    InfoBoxSettings settings;
    settings.SetDefaults();
    Profile::Load(map, settings);

    ok1(settings.panels[7].text[0].title == "Page");
    ok1(settings.panels[7].text[0].value == "Cruise");
    ok1(settings.panels[7].text[0].comment == "one more thing");
  }

  /* a missing line stays empty */
  {
    ProfileMap map;
    map.Set("InfoBoxPanel7Title0", "only a title");

    InfoBoxSettings settings;
    settings.SetDefaults();
    Profile::Load(map, settings);

    ok1(settings.panels[7].text[0].title == "only a title");
    ok1(settings.panels[7].text[0].value.empty());
    ok1(settings.panels[7].text[0].comment.empty());
  }
}

static void
TestMacCreadyLimits()
{
  TaskBehaviour settings{};

  ProfileMap map;
  map.Set(ProfileKeys::TaskMacCready, 80u);
  map.Set(ProfileKeys::SafetyMacCready, 150u);
  Profile::Load(map, settings);
  ok1(equals(settings.task_mc, TaskBehaviour::TASK_MC_MAX));
  ok1(equals(settings.safety_mc, TaskBehaviour::SAFETY_MC_MAX));

  map.Set(ProfileKeys::TaskMacCready, 5u);
  map.Set(ProfileKeys::SafetyMacCready, 32u);
  Profile::Load(map, settings);
  ok1(equals(settings.task_mc, 0.5));
  ok1(equals(settings.safety_mc, 3.2));
}


#ifdef HAVE_TRACKING
static void
TestTrackingProfile()
{
  ProfileMap map;
  TrackingSettings settings;
  settings.SetDefaults();

  /* Load LiveTrack24 settings from the profile. */
  map.Set(ProfileKeys::LiveTrack24Enabled, true);
  map.Set(ProfileKeys::LiveTrack24Username, "lt24-user");
  map.Set(ProfileKeys::LiveTrack24Password, "lt24-password");
  map.Set(ProfileKeys::LiveTrack24TrackingInterval, 45u);
  map.Set(ProfileKeys::LiveTrack24TrackingVehicleType,
          unsigned(LiveTracking::Settings::VehicleType::PARAGLIDER));
  map.Set(ProfileKeys::LiveTrack24TrackingVehicleName, "LT24 glider");
  map.Set(ProfileKeys::LiveTrack24Privacy,
          unsigned(LiveTracking::Settings::Privacy::PRIVATE));
  map.Set(ProfileKeys::LiveTrack24AskStatus, false);
  map.Set(ProfileKeys::LiveTrack24DeviceID, "lt24-device-id");

  /* Load Loctome settings from the profile. */
  map.Set(ProfileKeys::LoctomeEnabled, true);
  map.Set(ProfileKeys::LoctomeUsername, "loctome-user");
  map.Set(ProfileKeys::LoctomePassword, "loctome-password");
  map.Set(ProfileKeys::LoctomeTrackingInterval, 75u);
  map.Set(ProfileKeys::LoctomeTrackingVehicleType,
          unsigned(Loctome::Settings::VehicleType::PARAGLIDER));
  map.Set(ProfileKeys::LoctomeTrackingVehicleName, "Loctome glider");
  map.Set(ProfileKeys::LoctomePrivacy,
          unsigned(Loctome::Settings::Privacy::PRIVATE));
  map.Set(ProfileKeys::LoctomeAskStatus, false);
  map.Set(ProfileKeys::LoctomeDeviceID, "loctome-device-id");

  Profile::Load(map, settings);

  ok1(settings.livetrack24.enabled);
  ok1(settings.livetrack24.username == "lt24-user");
  ok1(settings.livetrack24.password == "lt24-password");
  ok1(settings.livetrack24.interval == 45);
  ok1(settings.livetrack24.vehicleType ==
      LiveTracking::Settings::VehicleType::PARAGLIDER);
  ok1(settings.livetrack24.vehicle_name == "LT24 glider");
  ok1(settings.livetrack24.privacy == LiveTracking::Settings::Privacy::PRIVATE);
  ok1(!settings.livetrack24.ask_status);
  ok1(settings.livetrack24.device_id == "lt24-device-id");

  ok1(settings.loctome.enabled);
  ok1(settings.loctome.username == "loctome-user");
  ok1(settings.loctome.password == "loctome-password");
  ok1(settings.loctome.interval == 75);
  ok1(settings.loctome.vehicleType ==
      Loctome::Settings::VehicleType::PARAGLIDER);
  ok1(settings.loctome.vehicle_name == "Loctome glider");
  ok1(settings.loctome.privacy == Loctome::Settings::Privacy::PRIVATE);
  ok1(!settings.loctome.ask_status);
  ok1(settings.loctome.device_id == "loctome-device-id");

  /* Missing keys must leave the service defaults intact. */
  ProfileMap empty_map;
  TrackingSettings defaults;
  defaults.SetDefaults();
  Profile::Load(empty_map, defaults);

  ok1(!defaults.livetrack24.enabled);
  ok1(defaults.livetrack24.interval == 60);
  ok1(defaults.livetrack24.vehicleType ==
      LiveTracking::Settings::VehicleType::GLIDER);
  ok1(defaults.livetrack24.privacy == LiveTracking::Settings::Privacy::PUBLIC);
  ok1(defaults.livetrack24.ask_status);
  ok1(defaults.livetrack24.username.empty());
  ok1(defaults.livetrack24.password.empty());
  ok1(defaults.livetrack24.vehicle_name.empty());
  ok1(defaults.livetrack24.device_id.empty());



  /* The initializer creates an ID once and preserves it thereafter. */
  ProfileMap ids;
  Profile::InitLiveTrack24DeviceID(ids);

  StaticString<20> live_track24_id;
  ok1(ids.Get(ProfileKeys::LiveTrack24DeviceID, live_track24_id) &&
      !live_track24_id.empty());

  Profile::InitLiveTrack24DeviceID(ids);

  StaticString<20> live_track24_id_again;
  ok1(ids.Get(ProfileKeys::LiveTrack24DeviceID, live_track24_id_again) &&
      live_track24_id_again == live_track24_id);

  /* The Loctome initializer creates an ID once and preserves it. */
  ProfileMap loctome_ids;
  Profile::InitLoctomeDeviceID(loctome_ids);

  StaticString<20> loctome_id;
  ok1(loctome_ids.Get(ProfileKeys::LoctomeDeviceID, loctome_id) &&
      !loctome_id.empty());

  Profile::InitLoctomeDeviceID(loctome_ids);

  StaticString<20> loctome_id_again;
  ok1(loctome_ids.Get(ProfileKeys::LoctomeDeviceID, loctome_id_again) &&
      loctome_id_again == loctome_id);

  /* Invalid Loctome enum values must fall back to their defaults. */
  ProfileMap invalid_enums;
  invalid_enums.Set(ProfileKeys::LoctomeTrackingVehicleType, 6);
  invalid_enums.Set(ProfileKeys::LoctomePrivacy, 3);

  TrackingSettings invalid_settings;
  invalid_settings.SetDefaults();
  invalid_settings.loctome.vehicleType =
    Loctome::Settings::VehicleType::PARAGLIDER;
  invalid_settings.loctome.privacy =
    Loctome::Settings::Privacy::PRIVATE;

  Profile::Load(invalid_enums, invalid_settings);

  ok1(invalid_settings.loctome.vehicleType ==
      Loctome::Settings::VehicleType::GLIDER);
  ok1(invalid_settings.loctome.privacy ==
      Loctome::Settings::Privacy::PUBLIC);

  invalid_enums.Set(ProfileKeys::LoctomeTrackingVehicleType, -1);
  invalid_enums.Set(ProfileKeys::LoctomePrivacy, -1);

  invalid_settings.loctome.vehicleType =
    Loctome::Settings::VehicleType::PARAGLIDER;
  invalid_settings.loctome.privacy =
    Loctome::Settings::Privacy::PRIVATE;

  Profile::Load(invalid_enums, invalid_settings);

  ok1(invalid_settings.loctome.vehicleType ==
      Loctome::Settings::VehicleType::GLIDER);
  ok1(invalid_settings.loctome.privacy ==
      Loctome::Settings::Privacy::PUBLIC);
}
#endif

int main()
try {
  plan_tests(50
             + 5 + 5 + 4
             + 15
             + 4
             + 31 + 27 + 11 + 6 + 46 + 8 + 3 + 7 + 3 + 1 + 4 + 3 + 4 + 6 + 2 + 4 + 11
#ifdef HAVE_HTTP
             + 8
#endif
#ifdef HAVE_TRACKING
             + 35
#endif
             );

  TestMap();
  TestWriter();
  TestReader();
  TestMigration();
  TestWeatherPageCursorRoundTrip();
  TestInfoBoxCustomText();
  TestMacCreadyLimits();
  TestKeyStore();
  TestStoreMigration();
  TestStorePrecedence();
  TestStoreReassignedKey();

  /* Profile::Load() and Profile::Save() need a data directory for
     the companion and session files */
  const Path data_path("output/TestProfileData");
  /* an interrupted run leaves its files behind */
  Directory::Remove(data_path);
  Directory::CreateRecursive(data_path);
  SetSingleDataPath(data_path);
  AtScopeExit(data_path) { Directory::Remove(data_path); };
  Session::Load();

  TestSaveBeforeLoad();
  TestLoadThenSave();
  TestFailedLoadThenSave();
  TestStoreFiles();
  TestStorePathLike();
  TestRestoredProfile();
  TestLegacyKeysWithOtherFile();
  TestLegacyKeysNotWritable();
  TestSameFileTwice("profiles/both.prf");
  TestSameFileTwice("profiles/both.xpl");
  TestLegacyProfileWithoutPlane();
  TestLegacyProfileWithoutPilot();
  TestOnlyDeviceFile();
  TestPlaneFollowsDevice();
  TestUnreadableStoreFile();
#ifdef HAVE_HTTP
  TestSkySightProfileCompatibility();
#endif
#ifdef HAVE_TRACKING
  TestTrackingProfile();
#endif
  TestStopSaving();

  return exit_status();
} catch (...) {
  PrintException(std::current_exception());
  return EXIT_FAILURE;
}
