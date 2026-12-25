// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

// IWYU pragma: begin_exports
#include "Profile/Keys.hpp"
#include "Profile/ProfileMap.hpp"
#include "Repository/FileType.hpp"
// IWYU pragma: end_exports

#include <optional>
#include <span>
#include <string_view>
#include <vector>

class Path;
class AllocatedPath;

namespace Profile {

/**
 * Returns the absolute path of the current profile file.
 */
[[gnu::pure]]
Path
GetPath() noexcept;

/**
 * The files that are chosen along with the profile: who is flying,
 * where, and with which computer (see #Store).
 */
constexpr FileType companion_types[] = {
  FileType::PILOT, FileType::REGION, FileType::DEVICE,
};

/**
 * Returns the file of this companion type that was used at the last
 * start, or nullptr if that is not known.
 */
[[gnu::pure]]
AllocatedPath
GetLastStorePath(FileType type) noexcept;

/**
 * Is this the profile or one of the companion files that Load() has
 * read, which the next Save() would write again?
 */
[[gnu::pure]]
bool
IsFileInUse(Path path) noexcept;

/**
 * Returns the companion file that is named like this profile, e.g.
 * "pilots/club.xpl" for "profiles/club.prf".  For a profile outside
 * "profiles/", it is the file next to it.
 */
[[gnu::pure]]
AllocatedPath
GetStorePathLike(Path profile, FileType type) noexcept;

/**
 * Was this profile saved before the split into several files, with
 * no file of this companion type named like it yet?  Load() then
 * creates that file, unless SetStoreFile() names another one.
 */
[[gnu::pure]]
bool
NeedsStoreFile(Path profile, FileType type) noexcept;

/**
 * Choose the file of this companion type for the next Load().  With
 * nullptr, Load() takes the file named like the profile, the one used
 * last, or the only one there is.
 *
 * With #FileType::PLANE, choose the active plane, or none with an
 * empty path; with nullptr, the plane goes with the device file (see
 * FindDevicePlane()), unless the profile still names its own.
 */
void
SetStoreFile(FileType type, Path path) noexcept;

/**
 * Returns what SetStoreFile() has chosen, or nullptr.
 */
[[gnu::pure]]
Path
GetChosenStoreFile(FileType type) noexcept;

/**
 * What a file name given by the user means: "club" and "club.xpl"
 * are files in the directory of their type, anything else is a path.
 */
[[gnu::pure]]
AllocatedPath
ResolveFileName(Path name, FileType type) noexcept;

/**
 * The plane named by a profile that was saved before the plane was
 * chosen at startup.  Such a profile, typically one per glider,
 * selects its plane when it is loaded the first time; nullptr means
 * it has none, because the vario supplies the polar.  Returns
 * std::nullopt for a profile from after the split.
 */
[[gnu::pure]]
std::optional<AllocatedPath>
GetLegacyPlanePath(Path profile) noexcept;

/**
 * The plane that goes with this device file: the one last flown
 * with it, or, if it names none that exists, the one last flown with
 * the device file used last.  Returns an empty path if that was
 * flown without a plane, and nullptr if there is none.
 */
[[gnu::pure]]
AllocatedPath
FindDevicePlane(Path device) noexcept;

/**
 * A backup has put this profile back.  If it is from before the
 * split, it holds settings that the files named like it override.
 * Returns those files; once they are deleted, the next Load() splits
 * the profile again.
 *
 * @param restored all files the backup brought; one of these belongs
 * to the profile and is not returned
 */
[[nodiscard]]
std::vector<AllocatedPath>
FindStoreFilesOverRestoredProfile(
  Path profile, std::span<const AllocatedPath> restored) noexcept;

/**
 * A backup has replaced the files: do not write any of them again,
 * so that the next start reads what was restored.
 */
void
StopSaving() noexcept;

/** A restore has replaced nothing after all: undo StopSaving(). */
void
ResumeSaving() noexcept;

/**
 * A file has moved.  If it is a companion file in use or chosen for
 * the next Load(), continue with it at its new place.
 *
 * @return true if it was one of them
 */
bool
StoreFileMoved(Path old_path, Path new_path) noexcept;

/**
 * Loads the profile, and with it its companion files and the session
 * settings (see #Store).  Session::Load() must have been
 * called.
 *
 * Marks the in-memory map as loaded so Save() may write it.  A failed
 * or missing file still counts as loaded (first-run / empty profile).
 *
 * The map is left modified if a file holds keys that belong to
 * another one, so that the next Save() moves them.
 */
void
Load() noexcept;

/**
 * Loads the given profile file
 */
void
LoadFile(Path path) noexcept;

/**
 * Saves the profile: each key goes to the file that owns it, and only
 * the files whose contents changed are written.
 *
 * No-op if Load() has not run, even when the map is marked modified.
 * That keeps an unused -profile= path from being overwritten with an
 * empty map (for example Quit on the Fly / Simulator screen).
 *
 * Errors will be caught and logged.
 */
void
Save() noexcept;

/**
 * Saves the settings that a profile file holds into the given file
 */
void
SaveFile(Path path);

/**
 * Sets the profile files to load when calling Load()
 * @param override nullptr or file to load when calling Load()
 */
void
SetFiles(Path override_path) noexcept;

/**
 * Reads a configured path from the profile, and expands it with
 * ExpandLocalPath().
 *
 * @param value a buffer which can store at least MAX_PATH
 * characters
 */
[[gnu::pure]]
AllocatedPath
GetPath(std::string_view key) noexcept;

std::vector<AllocatedPath> GetMultiplePaths(std::string_view key,
                                            const char *patterns);

void
SetPath(std::string_view key, Path value) noexcept;

[[gnu::pure]]
bool
GetPathIsEqual(std::string_view key, Path value) noexcept;

} // namespace Profile
