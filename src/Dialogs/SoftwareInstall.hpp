// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/*
 * Installing a release.  Each platform which can (HAVE_SOFTWARE_INSTALL)
 * implements these functions in its own file, which build/main.mk
 * picks: SoftwareInstall/AppImage.cpp.  The check and the message box in
 * SoftwareUpdate.cpp are shared.
 */

#include <functional>

struct SoftwareRecord;
struct SoftwarePackage;
class Path;

/**
 * Is the aircraft flying?  Then tell the pilot and return true.  An
 * installer asks again after each of its dialogs, because a flight
 * may start while one is open.  Implemented in SoftwareUpdate.cpp.
 */
bool
RefuseSoftwareInstallInFlight() noexcept;

/**
 * Run @a install and show its error, unless the aircraft is flying.
 * Implemented in SoftwareUpdate.cpp.
 */
void
RunSoftwareInstall(const std::function<void()> &install) noexcept;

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
