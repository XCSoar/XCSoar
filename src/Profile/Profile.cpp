// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Profile.hpp"
#include "Asset.hpp"
#include "Current.hpp"
#include "DeviceFile.hpp"
#include "File.hpp"
#include "KeyStore.hpp"
#include "LocalPath.hpp"
#include "Compatibility/path.h"
#include "util/CharUtil.hxx"
#include "LogFile.hpp"
#include "Repository/FileType.hpp"
#include "Map.hpp"
#include "Session/SessionState.hpp"
#include "lib/fmt/PathFormatter.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "util/Compiler.h"
#include "util/StringAPI.hxx"
#include "util/StringCompare.hxx"
#include "util/StringUtil.hpp"

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>
#include <cassert>
#include <windef.h> /* for MAX_PATH */

#define XCSPROFILE "default.prf"
#define OLDXCSPROFILE "xcsoar-registry.prf"

static AllocatedPath startProfileFile = nullptr;

/** True after Load() has been called for startProfileFile. */
static bool loaded = false;

/**
 * The contents of the files that have no module of their own, as
 * last read or written.  The other two stores keep theirs:
 * DeviceFile::Map() and Session::Settings().
 */
static ProfileMap profile_image;
static ProfileMap pilot_image;
static ProfileMap region_image;

/**
 * A file that is chosen along with the profile.
 */
struct CompanionFile {
  FileType type;
  Profile::Store store;

  /** nullptr for the device file, which DeviceFile reads and writes */
  ProfileMap *image;

  /** the session setting that remembers the file used last */
  std::string_view last_used_key;

  /** What SetStoreFile() asked for; nullptr lets Load() choose. */
  AllocatedPath chosen = nullptr;

  /** The file that Load() has read. */
  AllocatedPath path = nullptr;
};

static CompanionFile companions[] = {
  {FileType::PILOT, Profile::Store::PILOT, &pilot_image,
   ProfileKeys::PilotFile},
  {FileType::REGION, Profile::Store::REGION, &region_image,
   ProfileKeys::RegionFile},
  {FileType::DEVICE, Profile::Store::DEVICE, nullptr,
   ProfileKeys::DeviceFile},
};

static_assert(std::size(companions) ==
              std::size(Profile::companion_types));

static CompanionFile &
GetCompanion(FileType type) noexcept
{
  for (auto &i : companions)
    if (i.type == type)
      return i;

  gcc_unreachable();
}

static Profile::StoreImages
GetStoreImages() noexcept
{
  using Profile::Store;

  Profile::StoreImages images;
  images[std::size_t(Store::PROFILE)] = {&profile_image};
  for (const auto &i : companions)
    if (i.image != nullptr)
      images[std::size_t(i.store)] = {i.image};
  images[std::size_t(Store::DEVICE)] = {&DeviceFile::Map()};
  images[std::size_t(Store::SESSION)] = {
    &Session::Settings(), Session::IsNativeKey,
  };
  return images;
}

[[gnu::pure]]
static bool
IsAnyModified(const Profile::StoreImages &images) noexcept
{
  return std::any_of(images.begin(), images.end(), [](const auto &i){
    return i.image->IsModified();
  });
}

[[gnu::pure]]
static bool
HasKeysOf(const ProfileMap &image, Profile::Store store) noexcept
{
  for (const auto &[key, value] : image)
    if (Profile::GetKeyStore(key) == store)
      return true;

  return false;
}

/**
 * Does this profile still hold settings that other files own now?
 */
[[gnu::pure]]
static bool
IsFromBeforeSplit(const ProfileMap &profile) noexcept
{
  return HasKeysOf(profile, Profile::Store::SESSION) ||
    std::any_of(std::begin(companions), std::end(companions),
                [&profile](const auto &i){
                  return HasKeysOf(profile, i.store);
                });
}

/**
 * The files of this type that can be chosen at startup.
 */
struct FileCount {
  /** the first one found */
  AllocatedPath path = nullptr;
  unsigned count = 0;
};

static FileCount
CountFiles(FileType type) noexcept
{
  struct Visitor final : File::Visitor {
    FileCount result;

    void Visit(Path path, [[maybe_unused]] Path filename) override {
      if (DeviceFile::IsLegacyFile(path))
        return;

      if (++result.count == 1)
        result.path = path;
    }
  } visitor;

  /* where the startup dialog looks, too */
  const char *pattern = GetFileTypePatterns(type);
  Directory::VisitSpecificFiles(GetPrimaryDataPath(), pattern, visitor,
                                false);
  Directory::VisitSpecificFiles(LocalPath(GetFileTypeDefaultDir(type)),
                                pattern, visitor, true);

  return std::move(visitor.result);
}

/**
 * The only file of this type that the startup dialog offers, or
 * nullptr if there is none or more than one.
 */
static AllocatedPath
FindOnlyFile(FileType type) noexcept
{
  auto files = CountFiles(type);
  return files.count == 1 ? std::move(files.path) : nullptr;
}

/**
 * Which file goes with this profile?
 *
 * @param from_before_split IsFromBeforeSplit() of the profile as it
 * was read, before the settings of other companions were set aside
 */
static AllocatedPath
ChooseCompanionFile(const CompanionFile &companion,
                    bool from_before_split) noexcept
{
  if (companion.chosen != nullptr) {
    /* a file of another kind, the profile itself for example, would
       be written over by each store that has it */
    const char *suffix = GetFileTypeSuffix(companion.type);
    const Path chosen(companion.chosen);
    if (chosen.EndsWithIgnoreCase(suffix) && chosen != startProfileFile)
      return AllocatedPath(chosen);

    LogFormat("Ignoring %s: not a %s file of its own",
              companion.chosen.c_str(), suffix);
  }

  auto like_profile =
    Profile::GetStorePathLike(startProfileFile, companion.type);
  if (File::Exists(like_profile))
    return like_profile;

  if (from_before_split)
    /* a profile from before the split: its settings move to a new
       file of the same name, and not into one that belongs to
       another profile; where it has none, it had the defaults */
    return like_profile;

  if (auto last_used = Profile::GetLastStorePath(companion.type);
      last_used != nullptr && File::Exists(last_used))
    return last_used;

  if (auto only = FindOnlyFile(companion.type); only != nullptr)
    return only;

  return like_profile;
}

static bool
LoadFileLogged(ProfileMap &map, Path path) noexcept
{
  try {
    Profile::LoadFile(map, path);
    LogFmt("Loaded profile from {}", path);
    return true;
  } catch (...) {
    LogError(std::current_exception(), "Failed to load profile");
    return false;
  }
}

/**
 * The files that exist but could not be read by Load(): written,
 * they would lose what they hold.  The settings that are to move
 * there stay where they are until then.
 */
static std::vector<AllocatedPath> unreadable_files;

[[gnu::pure]]
static bool
IsUnreadable(Path path) noexcept
{
  return std::any_of(unreadable_files.begin(), unreadable_files.end(),
                     [path](const auto &i){ return i == path; });
}

/**
 * The file manager has moved a file: if it could not be read, it
 * still must not be written over.
 */
static void
MoveUnreadable(Path old_path, Path new_path) noexcept
{
  for (auto &i : unreadable_files)
    if (i == old_path)
      i = AllocatedPath(new_path);
}

static void
LoadImage(ProfileMap &image, Path path) noexcept
{
  image.Clear();

  if (File::Exists(path) && !LoadFileLogged(image, path))
    unreadable_files.emplace_back(path);

  image.SetModified(false);
}

static void
SaveImage(ProfileMap &image, Path path) noexcept
{
  if (!image.IsModified())
    return;

  if (IsUnreadable(path)) {
    LogFmt("Not saving {}: it could not be read", path);
    return;
  }

  try {
    LogFmt("Saving profile to {}", path);
    Profile::SaveFile(image, path);
    image.SetModified(false);
  } catch (...) {
    LogError(std::current_exception(), "Failed to save profile");
  }
}

/**
 * Write the files whose contents have changed.
 *
 * @return false if one of them could not be written
 */
static bool
SaveStores(const Profile::StoreImages &images) noexcept
{
  Session::Flush();
  DeviceFile::Save();
  for (const auto &i : companions)
    if (i.image != nullptr)
      SaveImage(*i.image, i.path);

  if (!File::Exists(startProfileFile))
    /* even if all settings so far went to the other files: the
       startup dialog and the profile list look for this one */
    profile_image.SetModified(true);

  SaveImage(profile_image, startProfileFile);

  return !IsAnyModified(images);
}

Path
Profile::GetPath() noexcept
{
  return startProfileFile;
}

AllocatedPath
Profile::GetLastStorePath(FileType type) noexcept
{
  return Session::Settings().GetPath(GetCompanion(type).last_used_key);
}

bool
Profile::IsFileInUse(Path path) noexcept
{
  if (path == startProfileFile)
    return true;

  return std::any_of(std::begin(companions), std::end(companions),
                     [path](const auto &i){ return i.path == path; });
}

AllocatedPath
Profile::GetStorePathLike(Path profile, FileType type) noexcept
{
  const char *suffix = GetFileTypeSuffix(type);

  /* two profiles must never share their files: profiles/a/club.prf
     goes with devices/a/club.xcd, and a profile that is not in
     profiles/ keeps them next to itself */
  const auto profiles_dir =
    LocalPath(GetFileTypeDefaultDir(FileType::PROFILE));
  const auto name = profile.RelativeTo(profiles_dir);
  if (name == nullptr)
    /* "club.xpl" given as the profile must not become its own pilot
       file */
    return profile.EndsWithIgnoreCase(suffix)
      ? AllocatedPath(profile) + suffix
      : profile.WithSuffix(suffix);

  return LocalPath(AllocatedPath::Build(GetFileTypeDefaultDir(type),
                                        name.WithSuffix(suffix)));
}

AllocatedPath
Profile::ResolveFileName(Path name, FileType type) noexcept
{
  if (!name.IsBase())
    return AllocatedPath(name);

  const auto dir = GetFileTypeDefaultDir(type);
  if (StringFind(name.c_str(), '.') != nullptr)
    return LocalPath(AllocatedPath::Build(dir, name));

  std::string with_suffix(name.c_str());
  with_suffix += GetFileTypeSuffix(type);
  return LocalPath(AllocatedPath::Build(dir, Path(with_suffix.c_str())));
}

/**
 * Read a profile file that is not the one in use, quietly.
 *
 * @return false if it could not be read
 */
static bool
PeekFile(ProfileMap &image, Path path) noexcept
{
  try {
    Profile::LoadFile(image, path);
    return true;
  } catch (...) {
    return false;
  }
}

bool
Profile::NeedsStoreFile(Path profile, FileType type) noexcept
{
  if (File::Exists(GetStorePathLike(profile, type)))
    return false;

  ProfileMap image;
  return PeekFile(image, profile) && IsFromBeforeSplit(image);
}

static AllocatedPath chosen_plane = nullptr;

/**
 * Where SetStoreFile() keeps its choice for this type, or nullptr if
 * files of this type are not chosen along with the profile.
 */
[[gnu::pure]]
static AllocatedPath *
FindChosen(FileType type) noexcept
{
  if (type == FileType::PLANE)
    return &chosen_plane;

  for (auto &i : companions)
    if (i.type == type)
      return &i.chosen;

  return nullptr;
}

void
Profile::SetStoreFile(FileType type, Path path) noexcept
{
  auto *chosen = FindChosen(type);
  assert(chosen != nullptr);
  *chosen = path;
}

Path
Profile::GetChosenStoreFile(FileType type) noexcept
{
  const auto *chosen = FindChosen(type);
  return chosen != nullptr ? Path(*chosen) : nullptr;
}

/**
 * The same file?  A path that comes from an archive has '/' where
 * one built here has '\\' on Windows, and a file system that
 * ignores case may have kept another spelling; a file that only
 * looks the same is left alone, which loses nothing.
 */
[[gnu::pure]]
static bool
IsSameFile(Path a, Path b) noexcept
{
  const char *p = a.c_str(), *q = b.c_str();
  for (;; ++p, ++q) {
    if (IsDirSeparator(*p)
        ? !IsDirSeparator(*q)
        : ToLowerASCII(*p) != ToLowerASCII(*q))
      return false;

    if (*p == '\0')
      return true;
  }
}

std::vector<AllocatedPath>
Profile::FindStoreFilesOverRestoredProfile(
  Path profile, std::span<const AllocatedPath> restored) noexcept
{
  std::vector<AllocatedPath> result;

  ProfileMap image;
  if (!PeekFile(image, profile))
    return result;

  for (const auto &i : companions) {
    if (!HasKeysOf(image, i.store))
      continue;

    auto path = GetStorePathLike(profile, i.type);
    if (File::Exists(path) &&
        std::none_of(restored.begin(), restored.end(),
                     [&path](const auto &r){ return IsSameFile(r, path); }))
      result.push_back(std::move(path));
  }

  return result;
}

static bool saving_stopped = false;

void
Profile::StopSaving() noexcept
{
  saving_stopped = true;
  DeviceFile::StopSaving();
  Session::StopSaving();
}

void
Profile::ResumeSaving() noexcept
{
  saving_stopped = false;
  DeviceFile::ResumeSaving();
  Session::ResumeSaving();
}

bool
Profile::StoreFileMoved(Path old_path, Path new_path) noexcept
{
  MoveUnreadable(old_path, new_path);

  for (const auto type : {FileType::PILOT, FileType::REGION,
                          FileType::DEVICE, FileType::PLANE})
    if (auto &chosen = *FindChosen(type);
        chosen != nullptr && chosen == old_path)
      chosen = new_path;

  for (auto &i : companions) {
    if (i.path != old_path)
      continue;

    i.path = new_path;
    if (i.type == FileType::DEVICE)
      DeviceFile::SetPath(new_path);

    map.SetPath(i.last_used_key, new_path);
    return true;
  }

  return false;
}

static constexpr std::string_view plane_key = "PlanePath";

std::optional<AllocatedPath>
Profile::GetLegacyPlanePath(Path profile) noexcept
{
  ProfileMap image;
  if (!PeekFile(image, profile) || !IsFromBeforeSplit(image))
    return std::nullopt;

  return image.GetPath(plane_key);
}

[[gnu::pure]]
static AllocatedPath
ReadDevicePlane(Path device) noexcept
{
  ProfileMap image;
  std::string value;
  if (device == nullptr || !PeekFile(image, device) ||
      !image.Get(plane_key, value))
    return nullptr;

  if (value.empty())
    return AllocatedPath("");

  auto plane = image.GetPath(plane_key);
  if (plane == nullptr || !File::Exists(plane))
    return nullptr;

  return plane;
}

AllocatedPath
Profile::FindDevicePlane(Path device) noexcept
{
  if (auto plane = ReadDevicePlane(device); plane != nullptr)
    return plane;

  return ReadDevicePlane(GetLastStorePath(FileType::DEVICE));
}

void
Profile::Clear() noexcept
{
  map.Clear();
  SetModified(false);
  loaded = false;

  profile_image.Clear();
  for (auto &i : companions) {
    if (i.image != nullptr)
      i.image->Clear();
    i.chosen = nullptr;
    i.path = nullptr;
  }

  chosen_plane = nullptr;
  unreadable_files.clear();
}

/**
 * A profile from before the split holds the settings of its pilot,
 * region and device.  They belong in the file named like the
 * profile; if another file was chosen, they must not leak into
 * that one.
 */
static void
SetAsideLegacyKeys(CompanionFile &companion) noexcept
{
  auto like_profile =
    Profile::GetStorePathLike(startProfileFile, companion.type);
  if (companion.path == like_profile)
    return;

  ProfileMap legacy;
  for (const auto &[key, value] : profile_image)
    if (Profile::GetKeyStore(key) == companion.store)
      legacy.Set(key, value.c_str());

  if (legacy.begin() == legacy.end())
    return;

  /* what the file named like the profile already has wins, as it
     does when that file is the chosen one */
  ProfileMap own;
  if (File::Exists(like_profile) && !PeekFile(own, like_profile)) {
    /* not to be written over: the settings stay in the profile */
    companion.path = std::move(like_profile);
    return;
  }
  own.SetModified(false);
  for (const auto &[key, value] : legacy)
    if (!own.Exists(key))
      own.Set(key, value.c_str());

  if (own.IsModified()) {
    try {
      Profile::SaveFile(own, like_profile);
    } catch (...) {
      LogError(std::current_exception(), "Failed to save profile");
      /* the settings have nowhere else to go; they stay in the
         profile, and the chosen file must not get them */
      companion.path = std::move(like_profile);
      return;
    }
  }

  for (const auto &[key, value] : legacy)
    profile_image.Remove(key);
}

void
Profile::Load() noexcept
{
  assert(startProfileFile != nullptr);

  LogString("Loading profiles");
  unreadable_files.clear();
  LoadImage(profile_image, startProfileFile);

  const bool from_before_split = IsFromBeforeSplit(profile_image);
  /* before it moves to the device file */
  const std::string legacy_plane = profile_image.Get(plane_key, "");

  for (auto &i : companions) {
    i.path = ChooseCompanionFile(i, from_before_split);
    SetAsideLegacyKeys(i);
    if (i.image != nullptr)
      LoadImage(*i.image, i.path);
  }

  DeviceFile::SetPath(GetCompanion(FileType::DEVICE).path);
  DeviceFile::Load();

  const auto images = GetStoreImages();
  LoadStores(map, images);

  if (chosen_plane != nullptr)
    map.SetPath(plane_key, chosen_plane);
  else if (!legacy_plane.empty())
    /* a profile from before the plane was chosen at startup, e.g.
       one of several profiles that are each for one glider */
    map.Set(plane_key, legacy_plane.c_str());
  else if (from_before_split)
    /* it had no plane file: the polar came from the vario, and the
       plane used last belongs to another profile */
    map.SetPath(plane_key, nullptr);
  else if (const auto plane =
           Profile::FindDevicePlane(GetCompanion(FileType::DEVICE).path);
           plane != nullptr)
    map.SetPath(plane_key, plane);
  else
    map.Remove(plane_key);

  map.SetPath(ProfileKeys::LastProfile, startProfileFile);
  for (const auto &i : companions)
    map.SetPath(i.last_used_key, i.path);

  loaded = true;

  SyncStores(images, map);
  Session::Flush();

  if (from_before_split)
    /* the files named like it are its own now, also those it had
       no settings for: they must exist for the next start to find
       them */
    for (const auto &i : companions)
      if (!File::Exists(i.path))
        images[std::size_t(i.store)].image->SetModified(true);

  /* a file that holds keys of another one gets rewritten by the next
     Save() */
  SetModified(IsAnyModified(images) || HasMovedKeys(images));

  if (from_before_split)
    /* now, not at exit: until its settings have moved out, the
       profile would choose its plane and files once more */
    Save();
}

void
Profile::LoadFile(Path path) noexcept
{
  LoadFileLogged(map, path);
}

void
Profile::Save() noexcept
{
  if (!loaded) {
    if (startProfileFile != nullptr)
      LogString("Skipping profile save: profile was never loaded");
    return;
  }

  if (!IsModified())
    return;

  if (saving_stopped) {
    LogString("Skipping profile save: a backup was restored");
    return;
  }

  LogString("Saving profiles");
  assert(startProfileFile != nullptr);

  const auto images = GetStoreImages();
  SyncStores(images, map);
  if (!SaveStores(images)) {
    LogString("Not all profile files could be saved");
    return;
  }

  /* only now that the files they have moved to are written */
  DropMovedKeys(images);
  if (SaveStores(images))
    SetModified(false);
}

void
Profile::SaveFile(Path path)
{
  LogFmt("Saving profile to {}", path);

  /* a profile file may be given to others: not the pilot's logins,
     nor the settings of this computer */
  const auto images = GetStoreImages();
  ProfileMap profile;
  for (const auto &[key, value] : map)
    if (BelongsTo(images, Store::PROFILE, key))
      profile.Set(key, value.c_str());

  SaveFile(profile, path);
}

void
Profile::SetFiles(Path override_path) noexcept
{
  /* only dirty the map after Load(): SetFiles() from -profile= runs
     while the map is still empty, and Save() must not persist that */
  if (loaded)
    SetModified(true);

  auto old_path = std::move(startProfileFile);
  startProfileFile = ResolveFileName(override_path != nullptr
                                     ? override_path
                                     : Path(XCSPROFILE),
                                     FileType::PROFILE);

  if (loaded) {
    /* the file manager has moved the profile */
    map.SetPath(ProfileKeys::LastProfile, startProfileFile);
    MoveUnreadable(old_path, startProfileFile);
  }
}
