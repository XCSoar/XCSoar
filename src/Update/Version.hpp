// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "util/VersionNumber.hxx"

class Path;

/**
 * Make the XCSoar executable @a program executable, run "PROGRAM
 * -version" and return the release version it prints.  This is what
 * a new release really contains, unlike its file name or an index.
 *
 * Throws if the program does not run (e.g. not for this CPU) or
 * prints something else.
 */
VersionNumber
ReadXCSoarVersion(Path program);
