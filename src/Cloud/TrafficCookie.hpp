// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

class SocketAddress;

/**
 * HMAC the XCSoar Cloud puts in #ACKPacket::flags.  A located
 * traffic request echoes it.  Zero is never a cookie: old clients
 * send zero.
 */
static constexpr std::size_t TRAFFIC_COOKIE_SECRET_SIZE = 32;

/**
 * 32 bytes from /dev/urandom.  A new secret only makes clients ping
 * again.
 */
std::array<std::byte, TRAFFIC_COOKIE_SECRET_SIZE>
ReadTrafficCookieSecret();

/**
 * Cookie for @p address, @p key and @p minute (unix time / 60).
 * Never zero.
 */
[[nodiscard]]
uint32_t
MakeTrafficCookie(
  std::span<const std::byte, TRAFFIC_COOKIE_SECRET_SIZE> secret,
  SocketAddress address, uint64_t key, int64_t minute) noexcept;

/**
 * True when @p cookie was issued for this address and key in
 * @p minute or the previous one.
 */
[[nodiscard]]
bool
CheckTrafficCookie(
  std::span<const std::byte, TRAFFIC_COOKIE_SECRET_SIZE> secret,
  uint32_t cookie, SocketAddress address, uint64_t key,
  int64_t minute) noexcept;
