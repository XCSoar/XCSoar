// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/*
 * Tells the pilot about a new XCSoar release announced in the main
 * repository index.  Only builds which xcsoar.org publishes have this
 * (HAVE_UPDATE_CHECK); store builds are updated by their store.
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
 * Read the cached main repository index.
 *
 * Throws if it cannot be read (e.g. not downloaded yet) or is
 * malformed.
 *
 * @return the newest release for this build, or std::nullopt if
 * there is no newer one
 */
std::optional<SoftwareRecord>
FindCachedSoftwareUpdate();

/**
 * Format a version like the release names: "7.50", or "7.50.1".
 */
[[gnu::pure]]
StaticString<16>
FormatSoftwareVersion(VersionNumber version) noexcept;

/**
 * The automatic check: look at the cached main repository index and
 * offer a new release, unless the pilot has skipped that version.
 * Errors are logged, not shown, because nobody asked for this check.
 *
 * @return true if a release was offered, or the pilot has checked
 * by hand in this session (CheckSoftwareUpdateModal())
 */
bool
OfferSoftwareUpdate() noexcept;

/**
 * The manual check of the settings page: download the main repository
 * index now.  Shows errors, and the message about a new release.
 */
void
CheckSoftwareUpdateModal() noexcept;
