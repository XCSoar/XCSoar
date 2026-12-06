// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstddef>
#include <span>

class Path;
class OperationEnvironment;

/*
 * Checking a KoboRoot.tgz before it is staged in /mnt/onboard/.kobo/,
 * where the Kobo firmware unpacks it while it boots.
 *
 * A signed package carries an Ed25519 signature in its gzip header,
 * as one "XS" subfield of the FEXTRA field, which gunzip skips.  The
 * signed message is KOBO_PACKAGE_SIGNATURE_CONTEXT followed by the
 * SHA-256 of everything after the header.  tools/sign_kobo_package.py
 * writes it.
 */

enum class KoboPackageSignature {
  /** signed with the given key */
  VALID,

  /** the signature does not match, or the header is malformed */
  INVALID,

  /** the package has no signature */
  MISSING,
};

/**
 * Check the signature of @a package against the Ed25519 public key
 * @a key.
 *
 * Throws on I/O error or if the file is shorter than a gzip header
 * with a signature; throws OperationCancelled.
 */
KoboPackageSignature
VerifyKoboPackageSignature(Path package, std::span<const std::byte, 32> key,
                           OperationEnvironment &env);

/**
 * Unpack the XCSoar program (opt/xcsoar/bin/xcsoar) of @a package to
 * @a destination, reading the whole package: the tar archive and the
 * gzip stream must be complete, and the program must appear once.
 *
 * Throws on error; throws OperationCancelled.
 */
void
ExtractKoboProgram(Path package, Path destination,
                   OperationEnvironment &env);
