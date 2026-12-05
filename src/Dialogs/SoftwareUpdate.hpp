// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/*
 * Tells the pilot about a new XCSoar release announced in the main
 * repository index.  Only builds which xcsoar.org publishes have this
 * (HAVE_UPDATE_CHECK); store builds are updated by their store.
 */

/**
 * Can this installation be updated from xcsoar.org?  False e.g. for
 * a Linux distribution package, which its package manager updates.
 */
[[gnu::pure]]
bool
IsSoftwareUpdateSupported() noexcept;

/**
 * Was the cached main repository index downloaded less than a day
 * ago?  The automatic check then uses it instead of downloading again.
 */
bool
IsRepositoryIndexFresh() noexcept;

/**
 * The automatic check: look at the cached main repository index and
 * offer a new release, unless the pilot has skipped that version.
 * Errors are logged, not shown, because nobody asked for this check.
 *
 * @return true if a release was offered
 */
bool
OfferSoftwareUpdate() noexcept;
