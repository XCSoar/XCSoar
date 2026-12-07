// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "CoDownloadToFile.hpp"
#include "Progress.hpp"
#include "lib/curl/Setup.hxx"
#include "lib/curl/CoStreamRequest.hxx"
#include "io/DigestOutputStream.hxx"
#include "io/LimitOutputStream.hxx"
#include "io/OutputStream.hxx"
#include "io/FileOutputStream.hxx"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "lib/sodium/SHA256.hxx"

#include <fmt/format.h>

#include <cassert>
#include <optional>

namespace Net {

HttpStatusError::HttpStatusError(unsigned _status)
  :std::runtime_error(fmt::format("HTTP status {}", _status)),
   status(_status) {}

Co::EagerTask<Curl::CoResponse>
CoDownloadToFile(CurlGlobal &curl, const char *url,
                 const char *username, const char *password,
                 Path path, std::array<std::byte, 32> *sha256,
                 ProgressListener &progress,
                 std::optional<uint_least64_t> max_size)
{
  assert(url != nullptr);
  assert(path != nullptr);

  FileOutputStream file(path);
  OutputStream *os = &file;

  std::optional<DigestOutputStream<SHA256State>> digest;
  if (sha256 != nullptr)
    os = &digest.emplace(*os);

  /* CURLOPT_MAXFILESIZE_LARGE alone does not suffice: older libcurl
     versions check it only against the announced Content-Length */
  std::optional<LimitOutputStream> limit;
  if (max_size)
    os = &limit.emplace(*os, *max_size);

  CurlEasy easy{url};
  Curl::Setup(easy);
  if (max_size)
    /* fail early if the server announces a larger body */
    easy.SetOption(CURLOPT_MAXFILESIZE_LARGE, curl_off_t(*max_size));
  easy.SetOption(CURLOPT_FOLLOWLOCATION, 1L);
  easy.SetOption(CURLOPT_MAXREDIRS, 10L);
  const Net::ProgressAdapter progress_adapter{easy, progress};

  if (username != nullptr)
    easy.SetOption(CURLOPT_USERNAME, username);
  if (password != nullptr)
    easy.SetOption(CURLOPT_PASSWORD, password);

  /* not CURLOPT_FAILONERROR: its error does not tell the status, and
     a caller may need it, e.g. to tell a file the server removed
     (404) from a server which is busy (503); the error page is
     discarded with the uncommitted file */
  auto response = co_await Curl::CoStreamRequest(curl, std::move(easy), *os);
  if (response.status >= 400)
    throw HttpStatusError{response.status};

  file.Commit();
  /* Android keeps the replaced file's mtime; publish the new one. */
  File::Touch(path);

  if (sha256 != nullptr)
    digest->Final(std::span{*sha256});

  co_return response;
}

} // namespace Net
