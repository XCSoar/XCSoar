// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DataLayoutMigration.hpp"

#include "DataFileLayout.hpp"
#include "DeviceFile.hpp"
#include "LocalPath.hpp"
#include "LogFile.hpp"
#include "Profile/Current.hpp"
#include "Profile/File.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Map.hpp"
#include "Profile/Profile.hpp"
#include "UtilsSettings.hpp"
#include "io/FileOutputStream.hxx"
#include "system/FileUtil.hpp"
#include "util/IterableSplitString.hxx"

#include <string>
#include <vector>

static constexpr char MIGRATION_MARKER[] = ".xcsoar-subdir-layout-v1";

using MovedEntries = std::vector<const MigrationEntry *>;

MigrationEntry::MigrationEntry(AllocatedPath &&_source_path,
                               AllocatedPath &&_destination_path,
                               FileType _type) noexcept
  : source_path(std::move(_source_path)),
    destination_path(std::move(_destination_path)),
    type(_type) {}

MigrationPlan
BuildMigrationPlan(Path root)
{
  struct Visitor final : Directory::DirEntryVisitor {
    Path root;
    MigrationPlan &plan;

    Visitor(Path _root, MigrationPlan &_plan) noexcept
      : root(_root), plan(_plan) {}

    void Visit(Path full, Path filename, bool is_dir) noexcept override {
      if (is_dir)
        return;

      if (!filename.IsValidFilename() ||
          filename == Path(MIGRATION_MARKER) ||
          filename == Path(DeviceFile::LEGACY_FILENAME))
        return;

      const auto relative_path = RelativePath(full);
      if (relative_path == nullptr || !relative_path.IsBase())
        return;

      const auto subdir = DataFileLayout::GetLayoutSubdirForDataFile(full);
      if (subdir == nullptr) {
        ++plan.skipped_unknown;
        return;
      }

      auto destination_path = LocalPath(AllocatedPath::Build(subdir, filename));
      if (File::ExistsAny(destination_path)) {
        ++plan.skipped_conflicts;
        return;
      }

      plan.moves.emplace_back(AllocatedPath(full),
                              std::move(destination_path),
                              DetectFileTypeByFilename(filename.c_str()));
    }
  };

  MigrationPlan plan;
  Visitor visitor(root, plan);
  Directory::VisitDirectoriesAndFiles(root, visitor, false);
  return plan;
}

static bool
UpdateSingleProfilePath(ProfileMap &profile, std::string_view key,
                        Path old_path, Path new_path)
{
  std::string value;
  if (!profile.Get(key, value) || value.empty())
    return false;

  const auto expanded = ExpandLocalPath(Path(value.c_str()));
  if (expanded == nullptr || expanded != old_path)
    return false;

  profile.SetPath(key, new_path);
  return true;
}

static bool
UpdateMultipleProfilePaths(ProfileMap &profile, std::string_view key,
                           Path old_path, Path new_path)
{
  std::string value;
  if (!profile.Get(key, value) || value.empty())
    return false;

  const auto contracted_new_path = ContractLocalPath(new_path);
  const char *new_value = contracted_new_path != nullptr
    ? contracted_new_path.c_str()
    : new_path.c_str();

  bool changed = false;
  std::string updated_value;
  for (const auto part : TIterableSplitString(value.c_str(), '|')) {
    if (!updated_value.empty())
      updated_value.push_back('|');

    const std::string current(part);
    const auto expanded = ExpandLocalPath(Path(current.c_str()));
    if (expanded != nullptr && expanded == old_path) {
      updated_value.append(new_value);
      changed = true;
    } else {
      updated_value.append(current);
    }
  }

  if (changed)
    profile.Set(key, updated_value);

  return changed;
}

static bool
UpdateProfileReferences(ProfileMap &profile, Path old_path, Path new_path)
{
  bool changed = false;

  bool key_changed = UpdateSingleProfilePath(profile, ProfileKeys::MapFile,
                                             old_path, new_path);
  changed |= key_changed;
  MapFileChanged |= key_changed;

  key_changed = UpdateMultipleProfilePaths(profile, ProfileKeys::WaypointFileList,
                                           old_path, new_path);
  changed |= key_changed;
  PrimaryWaypointFileChanged |= key_changed;
  WaypointFileChanged |= key_changed;

  key_changed = UpdateMultipleProfilePaths(
      profile, ProfileKeys::WatchedWaypointFileList, old_path, new_path);
  changed |= key_changed;
  WatchedWaypointFileChanged |= key_changed;
  WaypointFileChanged |= key_changed;

  key_changed = UpdateMultipleProfilePaths(profile, ProfileKeys::AirfieldFileList,
                                           old_path, new_path);
  changed |= key_changed;
  AirfieldFileChanged |= key_changed;

  key_changed = UpdateMultipleProfilePaths(profile, ProfileKeys::AirspaceFileList,
                                           old_path, new_path);
  changed |= key_changed;
  AirspaceFileChanged |= key_changed;

  key_changed = UpdateSingleProfilePath(profile, ProfileKeys::FlarmFile,
                                        old_path, new_path);
  changed |= key_changed;
  FlarmFileChanged |= key_changed;

  key_changed = UpdateSingleProfilePath(profile, ProfileKeys::RaspFile,
                                        old_path, new_path);
  changed |= key_changed;
  RaspFileChanged |= key_changed;

  key_changed = UpdateSingleProfilePath(profile, ProfileKeys::ChecklistFile,
                                        old_path, new_path);
  changed |= key_changed;
  ChecklistFileChanged |= key_changed;

  key_changed = UpdateSingleProfilePath(profile, ProfileKeys::InputFile,
                                        old_path, new_path);
  changed |= key_changed;
  InputFileChanged |= key_changed;

  changed |= UpdateSingleProfilePath(profile, "PlanePath", old_path, new_path);

  return changed;
}

bool
UpdateProfileReferences(Path old_path, Path new_path)
{
  bool changed = UpdateProfileReferences(Profile::map, old_path, new_path);

  if (Profile::GetPath() == old_path) {
    Profile::SetFiles(new_path);
    changed = true;
  }

  changed |= Profile::StoreFileMoved(old_path, new_path);

  return changed;
}

/**
 * The profiles and the pilot, region and device files: all files
 * that name data files.
 */
static void
CollectProfilePaths(std::vector<AllocatedPath> &paths)
{
  struct ProfileVisitor final : File::Visitor {
    std::vector<AllocatedPath> &paths;

    explicit ProfileVisitor(std::vector<AllocatedPath> &_paths) noexcept
      : paths(_paths) {}

    void Visit(Path path, Path) override {
      paths.emplace_back(path);
    }
  };

  ProfileVisitor visitor(paths);
  VisitDataFiles(GetFileTypePatterns(FileType::PROFILE), visitor);
  for (const auto type : Profile::companion_types)
    VisitDataFiles(GetFileTypePatterns(type), visitor);
}

static bool
UpdateProfileFromMoves(ProfileMap &profile, const MovedEntries &moved_entries)
{
  bool changed = false;

  for (const auto *entry : moved_entries)
    changed |= UpdateProfileReferences(profile,
                                       entry->source_path,
                                       entry->destination_path);

  return changed;
}

static void
UpdateAllProfilesFromMoves(const MovedEntries &moved_entries)
{
  /* this runs BEFORE the profile is selected and loaded (see
     LoadProfile() in Startup.cpp): update every profile file directly
     on disk.  Profile::map is not loaded yet, so it must be neither
     read nor saved here - a Profile::Save() at this point would
     overwrite the selected profile file with an empty map */

  std::vector<AllocatedPath> profile_paths;
  CollectProfilePaths(profile_paths);

  for (const auto &profile_path : profile_paths) {
    ProfileMap profile;
    try {
      Profile::LoadFile(profile, profile_path);
      if (!UpdateProfileFromMoves(profile, moved_entries))
        continue;

      Profile::SaveFile(profile, profile_path);
    } catch (...) {
      std::string message = "Failed to update migrated profile: ";
      message += profile_path.c_str();
      LogError(std::current_exception(), message.c_str());
    }
  }

  /* an explicitly selected profile (e.g. a full-path "-profile=")
     may itself have been moved: adjust only the in-memory path here,
     the migrated file is then loaded normally by Profile::Load() */
  const Path active_profile_path = Profile::GetPath();
  if (active_profile_path != nullptr)
    for (const auto *entry : moved_entries)
      if (entry->source_path == active_profile_path) {
        Profile::SetFiles(entry->destination_path);
        break;
      }

  /* the same for files named by "-pilot=" and the like */
  for (const auto *entry : moved_entries)
    Profile::StoreFileMoved(entry->source_path, entry->destination_path);
}

/**
 * 7.46 briefly stored plane files in profiles/planes. Move those into
 * planes/ even when the layout marker is already present.
 */
static void
MovePlanesFromProfiles() noexcept
{
  const auto source_dir =
    LocalPath(AllocatedPath::Build(Path("profiles"), Path("planes")));
  const auto dest_dir = LocalPath(GetFileTypeDefaultDir(FileType::PLANE));

  struct Visitor final : Directory::DirEntryVisitor {
    std::vector<AllocatedPath> files;

    void Visit(Path full, Path filename, bool is_dir) noexcept override {
      if (is_dir || !filename.IsValidFilename())
        return;
      if (!FilenameMatchesFileType(filename.c_str(), FileType::PLANE))
        return;

      files.emplace_back(full);
    }
  };

  std::vector<MigrationEntry> entries;

  if (Directory::Exists(source_dir)) {
    Directory::CreateRecursive(dest_dir);

    Visitor visitor;
    Directory::VisitDirectoriesAndFiles(source_dir, visitor, false);

    for (auto &source : visitor.files) {
      auto destination = AllocatedPath::Build(dest_dir, source.GetBase());
      if (File::ExistsAny(destination))
        continue;
      if (!File::Rename(source, destination))
        continue;

      entries.emplace_back(std::move(source), std::move(destination),
                           FileType::PLANE);
    }
  }

  /* A previous startup can rename the plane and then fail to save
     the profile.  The old path is gone, so the move above records
     nothing.  Rewrite a profile that still names that old path. */
  if (Directory::Exists(dest_dir)) {
    Visitor already_there;
    Directory::VisitDirectoriesAndFiles(dest_dir, already_there, false);

    for (auto &destination : already_there.files) {
      bool queued = false;
      for (const auto &entry : entries)
        if (entry.destination_path.GetBase() == destination.GetBase())
          queued = true;
      if (queued)
        continue;

      auto old_path = AllocatedPath::Build(source_dir, destination.GetBase());
      if (File::ExistsAny(old_path))
        continue;

      entries.emplace_back(std::move(old_path), std::move(destination),
                           FileType::PLANE);
    }
  }

  if (entries.empty())
    return;

  MovedEntries moved;
  moved.reserve(entries.size());
  for (const auto &entry : entries)
    moved.push_back(&entry);

  UpdateAllProfilesFromMoves(moved);
}

void
MigrateDataLayoutToSubdirs() noexcept
{
  try {
    MovePlanesFromProfiles();

    const auto root = GetPrimaryDataPath();
    const auto marker = LocalPath(MIGRATION_MARKER);
    if (File::Exists(marker))
      return;

    const auto plan = BuildMigrationPlan(root);

    unsigned moved_count = 0;
    MovedEntries moved_entries;
    for (const auto &entry : plan.moves) {
      const auto parent = entry.destination_path.GetParent();
      if (parent != nullptr)
        Directory::CreateRecursive(parent);

      if (!File::Rename(entry.source_path, entry.destination_path))
        continue;

      ++moved_count;
      moved_entries.push_back(&entry);
    }

    if (!moved_entries.empty()) {
      UpdateAllProfilesFromMoves(moved_entries);
    }

    if (plan.moves.empty() || moved_count > 0) {
      FileOutputStream marker_file(marker, FileOutputStream::Mode::CREATE);
      marker_file.Commit();
    } else if (!plan.moves.empty()) {
      LogFormat("Data layout migration: all %u file moves failed",
                unsigned(plan.moves.size()));
    }
  } catch (...) {
    LogError(std::current_exception());
  }
}
