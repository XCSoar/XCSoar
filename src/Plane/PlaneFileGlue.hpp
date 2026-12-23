// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

class Path;
class AllocatedPath;
struct Plane;
class GlidePolar;
class KeyValueFileReader;
class KeyValueFileWriter;

namespace PlaneGlue {

/**
 * Missing values are set to defaults, except for the polar and its
 * reference mass.
 *
 * Throws on I/O error.
 *
 * @return false if the polar or its reference mass is missing
 */
bool
Read(Plane &plane, KeyValueFileReader &reader);

/**
 * Read a plane file which may be incomplete, to let the user repair
 * it.  Missing values are set to defaults.
 *
 * Throws on I/O error.
 *
 * @return false if the polar or its reference mass is missing; such a
 * plane must not be activated
 */
bool
ReadPartialFile(Plane &plane, Path path);

/**
 * @return false if the file cannot be read or is not a valid plane;
 * the plane is then left unchanged
 */
bool
ReadFile(Plane &plane, Path path) noexcept;

/**
 * Throws on I/O error.
 */
void
Write(const Plane &plane, KeyValueFileWriter &writer);

/**
 * Throws on I/O error.
 */
void
WriteFile(const Plane &plane, Path path);

/**
 * Rename a plane file, replacing an existing one.  Creates the
 * directory of the new path if necessary.
 *
 * Throws on I/O error; the old file is then left unchanged.
 */
void
RenameFile(Path old_path, Path new_path);

/**
 * Search .xcp files in the data directory for a plane matching
 * the given registration.
 *
 * @return path to the matching .xcp file, or nullptr if not found
 */
AllocatedPath
FindByRegistration(const char *registration);

/**
 * Create a new .xcp plane profile from the given polar and identity.
 * An existing file is never replaced; the name gets a number instead.
 *
 * @return path of the created file, or nullptr if no name was free
 * Throws on I/O error.
 */
AllocatedPath
CreateFromPolar(const char *registration,
                const char *competition_id,
                const char *glider_type,
                const GlidePolar &polar);

} // namespace PlaneGlue
