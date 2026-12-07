// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/*
 * Tells the pilot about a new XCSoar release announced in a
 * repository index (the main one, or a user repository), and on the
 * AppImage about one found on removable storage.  Only builds which
 * xcsoar.org publishes have this (HAVE_UPDATE_CHECK); store builds
 * are updated by their store.
 */

#include "Repository/FileRepository.hpp"
#include "util/StaticString.hxx"

#include <optional>
#include <string_view>

/**
 * This CPU, as the repository "architecture" field and the AppImage
 * file names call it; empty where no package names one.
 */
#ifdef __x86_64__
constexpr std::string_view UPDATE_ARCHITECTURE = "x86_64";
#elif defined(__aarch64__)
constexpr std::string_view UPDATE_ARCHITECTURE = "aarch64";
#elif defined(__arm__)
constexpr std::string_view UPDATE_ARCHITECTURE = "armhf";
#else
constexpr std::string_view UPDATE_ARCHITECTURE{};
#endif

/**
 * Can this installation be updated from xcsoar.org?  False e.g. for
 * a Linux distribution package, which its package manager updates.
 */
bool
IsSoftwareUpdateSupported() noexcept;

/**
 * Is the automatic check enabled (and supported)?
 */
bool
IsSoftwareUpdateCheckEnabled() noexcept;

/**
 * Was the cached main repository index downloaded less than a day
 * ago?  The automatic check then uses it instead of downloading again.
 */
bool
IsRepositoryIndexFresh() noexcept;

/**
 * Read the cached repository indexes: the main one and those of the
 * user repositories.  A user repository whose index is not cached
 * (not downloaded yet) is skipped.
 *
 * Throws if no release was found and the main index cannot be read
 * (e.g. not downloaded yet) or is malformed.
 *
 * @param report_user_errors throw if the cached index of a user
 * repository cannot be read or is malformed, instead of logging and
 * skipping it
 * @return the newest release for this build, or std::nullopt if
 * there is no newer one
 */
std::optional<SoftwareRecord>
FindCachedSoftwareUpdate(bool report_user_errors = false);

/**
 * Format a version like the release names: "7.50", or "7.50.1".
 */
[[gnu::pure]]
StaticString<16>
FormatSoftwareVersion(VersionNumber version) noexcept;

/**
 * The automatic check: look at the cached repository indexes and
 * offer a new release, unless the pilot has skipped that version.
 * Errors are logged, not shown, because nobody asked for this check.
 *
 * @return true if a release was offered, or the pilot has checked
 * by hand in this session (CheckSoftwareUpdateModal())
 */
bool
OfferSoftwareUpdate() noexcept;

/**
 * The manual check of the settings page: download the repository
 * indexes now.  Shows errors, and the message about a new release
 * only if XCSoar cannot install it: the page shows the version and
 * offers "Download and install" itself.
 */
void
CheckSoftwareUpdateModal() noexcept;

#ifdef HAVE_STORAGE_SOFTWARE_INSTALL

/**
 * Can InstallSoftwareFromFile() install anything here?
 */
bool
CanInstallSoftwareFromFile() noexcept;

/**
 * Let the pilot choose a package, and install it if it is newer than
 * the running version.  Shows errors.
 */
void
InstallSoftwareFromFile() noexcept;

#ifdef ANDROID
/**
 * Let the pilot choose the folder on a USB stick or SD card which
 * XCSoar searches for a new APK when it is inserted (Android lets
 * XCSoar read only folders the pilot chose), and list the packages in
 * it.  Shows errors.  Implemented in SoftwareInstall/Android.cpp.
 */
void
ChooseSoftwareUpdateFolder() noexcept;
#endif

#include <memory>

class StorageManager;
class StorageEventListener;

/**
 * Create a listener which looks for a newer AppImage on removable
 * storage when it is inserted, and offers to install it.  Not while
 * flying, and not if the update check is disabled.  It registers
 * itself with @a manager until it is destroyed; destroy it on the UI
 * thread, before @a manager.
 */
std::unique_ptr<StorageEventListener>
CreateStorageSoftwareUpdate(StorageManager &manager) noexcept;

#endif
