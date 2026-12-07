// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "lib/curl/CoRequest.hxx"
#include "co/Task.hxx"

#include <array>
#include <cstddef> // for std::byte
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
 */
Co::EagerTask<Curl::CoResponse>
CoDownloadToFile(CurlGlobal &curl, const char *url,
                 const char *username, const char *password,
                 Path path, std::array<std::byte, 32> *sha256,
                 ProgressListener &progress);

} // namespace Net
