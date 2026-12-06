// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/*
 * Installing a release.  Each platform which can
 * (HAVE_SOFTWARE_INSTALL) implements these functions in its own file,
 * which build/main.mk picks: SoftwareInstall/AppImage.cpp,
 * SoftwareInstall/Kobo.cpp, SoftwareInstall/Android.cpp.  Installing
 * from storage is optional.  The check and the message box in
 * SoftwareUpdate.cpp are shared.
 */

#include "util/VersionNumber.hxx"

#include <functional>
#include <optional>
#include <string_view>

struct SoftwareRecord;
struct SoftwarePackage;
class Path;
class StorageDevice;

/**
 * Is the aircraft flying?  Then tell the pilot and return true.  An
 * installer asks again after each of its dialogs, because a flight
 * may start while one is open.  Implemented in SoftwareUpdate.cpp.
 */
bool
RefuseSoftwareInstallInFlight() noexcept;

/**
 * Run @a install and show its error, unless the aircraft is flying
 * or another installation is running: all of them stage the package
 * in the same file, and a dialog of one does not stop a storage
 * event or Android's file picker from starting another.
 * Implemented in SoftwareUpdate.cpp.
 */
void
RunSoftwareInstall(const std::function<void()> &install) noexcept;

/**
 * Is RunSoftwareInstall() running?  Implemented in SoftwareUpdate.cpp.
 */
[[gnu::pure]]
bool
IsSoftwareInstallRunning() noexcept;

/**
 * Download @a package to @a path, showing the progress, and check its
 * size and SHA-256.  The caller deletes @a path, also after an error.
 * Implemented in SoftwareUpdate.cpp.
 *
 * Throws on error.
 *
 * @return false if the pilot cancelled
 */
bool
DownloadSoftwarePackage(const SoftwarePackage &package, Path path);

/**
 * Can the package of @a record be installed here?  Without it, the
 * message offers no "Install".
 */
bool
CanInstallSoftware(const SoftwareRecord &record) noexcept;

/**
 * Download, check and install the package of @a record, asking the
 * pilot where needed, and tell the pilot how the new version starts.
 * The caller has checked that the aircraft is not flying.
 *
 * Throws on error.
 *
 * @return false if the pilot cancelled or refused
 */
bool
InstallSoftware(const SoftwareRecord &record);

#ifdef HAVE_STORAGE_SOFTWARE_INSTALL

/*
 * Optional: installing a package from the top-level folder of
 * removable storage (HAVE_STORAGE_SOFTWARE_INSTALL).
 */

/**
 * Can this installation install a package from storage at all?
 */
bool
CanInstallFromStorage() noexcept;

/**
 * Is a file of this name a package for this build?  Only the name is
 * known; installing checks what the file really is.  Called in a
 * thread.
 *
 * @return the version its name announces
 */
[[gnu::pure]]
std::optional<VersionNumber>
MatchStoragePackage(std::string_view name) noexcept;

/**
 * Copy @a name from @a device to @a path, showing the progress, and
 * check that it is not larger than a package may be.  The caller
 * deletes @a path, also after an error.  Implemented in
 * SoftwareUpdate.cpp.
 *
 * Throws on error.
 *
 * @return false if the pilot cancelled
 */
bool
CopyStoragePackage(const StorageDevice &device, Path name, Path path);

/**
 * Copy, check and install the package @a name (as matched by
 * MatchStoragePackage()) from @a device, like InstallSoftware().
 *
 * Throws on error.
 *
 * @return false if the pilot cancelled or refused
 */
bool
InstallStoragePackage(const StorageDevice &device, std::string_view name);

#endif
