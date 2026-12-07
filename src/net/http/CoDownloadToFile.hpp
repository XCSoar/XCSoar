// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "lib/curl/CoRequest.hxx"
#include "co/Task.hxx"

#include <array>
#include <cstddef> // for std::byte
#include <cstdint>
#include <optional>
#include <stdexcept>

class Path;
class ProgressListener;

namespace Net {

/**
 * The server answered with an HTTP error status (400 or above).
 */
class HttpStatusError : public std::runtime_error {
  unsigned status;

public:
  explicit HttpStatusError(unsigned _status);

  unsigned GetStatus() const noexcept {
    return status;
  }
};

/**
 * Download a URL into the specified file.
 *
 * Throws on error, #HttpStatusError for an HTTP error status.
 *
 * @param sha256 if not nullptr, receives the SHA-256 of the body
 * @param max_size if set, throw instead of writing more than this
 * number of bytes, e.g. for a body announced by untrusted input
 */
Co::EagerTask<Curl::CoResponse>
CoDownloadToFile(CurlGlobal &curl, const char *url,
                 const char *username, const char *password,
                 Path path, std::array<std::byte, 32> *sha256,
                 ProgressListener &progress,
                 std::optional<uint_least64_t> max_size = std::nullopt);

} // namespace Net
