// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DeviceFile.hpp"
#include "LocalPath.hpp"
#include "LogFile.hpp"
#include "Profile/File.hpp"
#include "Profile/Map.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"

namespace DeviceFile {

static AllocatedPath device_path = nullptr;

static ProfileMap state;

/** was #state read from the 7.47 file, which Save() has to remove? */
static bool loaded_from_legacy = false;

void
SetPath(Path path) noexcept
{
  device_path = path;
}

/**
 * The file exists but could not be read: written, it would lose what
 * it holds.
 */
static bool read_failed = false;

void
Load() noexcept
{
  state.Clear();
  state.SetModified(false);
  loaded_from_legacy = false;
  read_failed = false;

  const auto legacy_path = LocalPath(LEGACY_FILENAME);
  const bool exists = device_path != nullptr && File::Exists(device_path);
  if (!exists && !File::Exists(legacy_path))
    /* no device file yet; the first Save() call will create it */
    return;

  try {
    Profile::LoadFile(state, exists ? Path(device_path) : Path(legacy_path));
    loaded_from_legacy = !exists;
  } catch (...) {
    LogError(std::current_exception(), "Failed to load device file");
    read_failed = true;
  }

  state.SetModified(loaded_from_legacy);
}

static bool saving_stopped = false;

void
StopSaving() noexcept
{
  saving_stopped = true;
}

void
ResumeSaving() noexcept
{
  saving_stopped = false;
}

void
Save() noexcept
{
  if (saving_stopped || device_path == nullptr || !state.IsModified())
    return;

  if (read_failed) {
    LogString("Not saving the device file: it could not be read");
    return;
  }

  try {
    Profile::SaveFile(state, device_path);
    state.SetModified(false);
  } catch (...) {
    LogError(std::current_exception(), "Failed to save device file");
    return;
  }

  if (loaded_from_legacy) {
    File::Delete(LocalPath(LEGACY_FILENAME));
    loaded_from_legacy = false;
  }
}

ProfileMap &
Map() noexcept
{
  return state;
}

} // namespace DeviceFile
