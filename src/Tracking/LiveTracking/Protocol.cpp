// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Protocol.hpp"
#include "util/CharUtil.hxx"
#include "util/MD5.hpp"
#include "util/NumberParser.hxx"

#include <fmt/format.h>

#include <span>

namespace LiveTracking {

static MD5
Hash(std::string_view a, std::string_view b = {},
     std::string_view c = {}) noexcept
{
  MD5 md5;
  md5.Initialise();
  for (const auto s : {a, b, c})
    md5.Append(std::as_bytes(std::span{s}));
  md5.Finalize();
  return md5;
}

static std::string
HexDigest(const MD5 &md5)
{
  char buffer[MD5::DIGEST_LENGTH + 1];
  md5.GetDigest(buffer);
  return buffer;
}

/** Base64 with "-" and "_" for "+" and "/", without "=" padding. */
static std::string
Base64Url(std::span<const std::byte> src)
{
  static constexpr char alphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

  std::string result;
  for (std::size_t i = 0; i < src.size(); i += 3) {
    uint32_t n = uint32_t(src[i]) << 16;
    if (i + 1 < src.size())
      n |= uint32_t(src[i + 1]) << 8;
    if (i + 2 < src.size())
      n |= uint32_t(src[i + 2]);

    result += alphabet[(n >> 18) & 0x3f];
    result += alphabet[(n >> 12) & 0x3f];
    if (i + 1 < src.size())
      result += alphabet[(n >> 6) & 0x3f];
    if (i + 2 < src.size())
      result += alphabet[n & 0x3f];
  }

  return result;
}

std::string
MakeToken(std::string_view password, SessionID session,
          std::string_view app_secret)
{
  std::string lower{password};
  for (char &ch : lower)
    ch = ToLowerASCII(ch);

  const std::string password_md5 = HexDigest(Hash(lower));
  const std::string session_md5 =
    HexDigest(Hash(password_md5, fmt::format("{}", session)));
  const auto digest =
    Hash(session_md5, password_md5, app_secret).GetRawDigest();
  return Base64Url(digest);
}

std::optional<Reply>
ParseReply(std::string_view body) noexcept
{
  const auto semicolon = body.find(';');
  if (semicolon == body.npos || semicolon == 0)
    return std::nullopt;

  const auto code = ParseInteger<unsigned>(body.substr(0, semicolon));
  if (!code)
    return std::nullopt;

  body = body.substr(semicolon + 1);

  std::string_view message = body, data;
  if (const auto newline = body.find('\n'); newline != body.npos) {
    message = body.substr(0, newline);
    data = body.substr(newline + 1);
  }

  if (message.ends_with('\r'))
    message.remove_suffix(1);
  while (!data.empty() && IsWhitespaceOrNull(data.back()))
    data.remove_suffix(1);

  return Reply{*code, message, data};
}

std::string
Escape(std::string_view src)
{
  std::string result;
  for (const char ch : src) {
    if (IsAlphaNumericASCII(ch) || ch == '-' || ch == '.' || ch == '_' ||
        ch == '~')
      result += ch;
    else
      result += fmt::format("%{:02X}", (unsigned char)ch);
  }
  return result;
}

} // namespace LiveTracking
