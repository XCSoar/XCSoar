// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "LocalPath.hpp"
#include "system/Path.hpp"

#include <cstdint>
#include <string_view>

class ProfileMap;

/**
 * Manages the device file, "devices/NAME.xcd" in the XCSoarData
 * directory.
 *
 * It describes this computer and what it is plugged into: the
 * display, the ports and instruments (#Profile::Store::DEVICE), and
 * how to start.  Unlike a profile, it is not meant to be copied to
 * other computers, and changing it never touches a (possibly shared)
 * profile file.  One computer can have several, e.g. one for a club
 * glider and one for a simulator.
 */
namespace DeviceFile {

/**
 * The one device file that XCSoar 7.47 kept in the data directory.
 * It has to stay there until Save() has moved it to a named file.
 */
static constexpr char LEGACY_FILENAME[] = "device.xcd";

/**
 * Is this the 7.47 file?  It is not one to choose: its settings move
 * to the chosen file.
 */
[[gnu::pure]]
inline bool
IsLegacyFile(Path path) noexcept
{
  /* the name first: this is asked for each file of every file list,
     and LocalPath() allocates */
  return path.GetBase() == Path(LEGACY_FILENAME) &&
    path == LocalPath(LEGACY_FILENAME);
}

/**
 * Choose the file for Load() and Save().  nullptr means that none
 * has been chosen yet.
 */
void
SetPath(Path path) noexcept;

/**
 * Load the device file into memory.  A missing file is not an error;
 * it leaves all values at their defaults.
 *
 * If the chosen file does not exist, or none was chosen, then the
 * "device.xcd" that XCSoar 7.47 kept in the data directory is read
 * instead.  The first Save() moves it to the chosen file.
 */
void
Load() noexcept;

/**
 * Write the in-memory state back to the device file if it was
 * modified.  Errors will be caught and logged.
 */
void
Save() noexcept;

/**
 * The file was replaced behind our back (a backup was restored): do
 * not write it again, so that the next start reads the new one.
 */
void
StopSaving() noexcept;

/** A restore has replaced nothing after all: undo StopSaving(). */
void
ResumeSaving() noexcept;

/**
 * The in-memory copy of the device file, for the profile to read its
 * settings from and to write them back to.
 */
ProfileMap &
Map() noexcept;

} // namespace DeviceFile
