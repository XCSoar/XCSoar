// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/*
 * Tells the pilot about a new XCSoar release announced in a
 * repository index (the main one, or a user repository).  Only
 * builds which xcsoar.org publishes have this (HAVE_UPDATE_CHECK);
 * store builds are updated by their store.
 */

#include "Repository/FileRepository.hpp"
#include "util/StaticString.hxx"

#include <optional>

/**
 * Can this installation be updated from xcsoar.org?  False e.g. for
 * a Linux distribution package, which its package manager updates.
 */
[[gnu::pure]]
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
