// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <string_view>

class Path;
class OperationEnvironment;

enum class AppImageSignature {
  /** Signed with the given key. */
  VALID,

  /** The image carries no embedded signature (no or an empty
      section). */
  MISSING,

  /** A signature is present but does not match the image and key. */
  INVALID,
};

/**
 * The OBS project key "home:xcsoar" (RSA 4096, fingerprint
 * 7F75A0977B6A0763FEDDAA0B2BEE75C8B33447C8) as an X.509 public key.
 * Update it together with unix/appimage-signing-key.asc and the manual.
 */
extern const std::string_view XCSOAR_APPIMAGE_SIGNING_KEY;

/**
 * Check the OpenPGP signature that OBS embeds in the ".sha256_sig"
 * section like "appimagetool --sign" does: it signs the hex SHA-256
 * digest of the image with that section and ".sig_key" zeroed.  The
 * key embedded in ".sig_key" is ignored; only @a public_key_pem is
 * trusted.
 *
 * Throws on I/O errors, cancellation, and if @a path is not an ELF
 * executable or its section table is malformed.
 *
 * @param public_key_pem a PEM "PUBLIC KEY", usually
 * #XCSOAR_APPIMAGE_SIGNING_KEY
 */
[[nodiscard]]
AppImageSignature
VerifyAppImageSignature(Path path, std::string_view public_key_pem,
                        OperationEnvironment &env);
