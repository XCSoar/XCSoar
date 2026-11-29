// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TrafficCookie.hpp"

#include "io/UniqueFileDescriptor.hxx"
#include "net/SocketAddress.hxx"
#include "util/ByteOrder.hxx"

#include <sodium/crypto_auth_hmacsha256.h>

#include <array>
#include <cstring>
#include <stdexcept>

static_assert(crypto_auth_hmacsha256_KEYBYTES ==
              TRAFFIC_COOKIE_SECRET_SIZE,
              "HMAC-SHA256 key is 32 bytes");

std::array<std::byte, TRAFFIC_COOKIE_SECRET_SIZE>
ReadTrafficCookieSecret()
{
  UniqueFileDescriptor fd;
  if (!fd.OpenReadOnly("/dev/urandom"))
    throw std::runtime_error("Failed to open /dev/urandom");

  std::array<std::byte, TRAFFIC_COOKIE_SECRET_SIZE> secret;
  if (fd.Read(std::span<std::byte>{secret}) != ssize_t(secret.size()))
    throw std::runtime_error("Failed to read the traffic cookie secret");
  return secret;
}

/**
 * HMAC-SHA256 over the source address, the client key and the minute.
 * The first four bytes are the cookie.
 */
static uint32_t
HashTrafficCookie(
  std::span<const std::byte, TRAFFIC_COOKIE_SECRET_SIZE> secret,
  SocketAddress address, uint64_t key, int64_t minute) noexcept
{
  std::size_t address_size = 0;
  if (!address.IsNull() && address.GetSize() > 0)
    address_size = std::size_t(address.GetSize());
  if (address_size > 128)
    address_size = 128;

  std::array<std::byte, 2 + 128 + 8 + 8> message{};
  const uint16_t size_be = ToBE16(uint16_t(address_size));
  std::memcpy(message.data(), &size_be, sizeof(size_be));
  if (address_size > 0)
    std::memcpy(message.data() + sizeof(size_be),
                address.GetAddress(), address_size);

  const uint64_t key_be = ToBE64(key);
  const uint64_t minute_be = ToBE64(uint64_t(minute));
  auto *tail = message.data() + sizeof(size_be) + address_size;
  std::memcpy(tail, &key_be, sizeof(key_be));
  std::memcpy(tail + sizeof(key_be), &minute_be, sizeof(minute_be));

  unsigned char out[crypto_auth_hmacsha256_BYTES];
  const auto *message_in =
    reinterpret_cast<const unsigned char *>(message.data());
  const auto *key_in =
    reinterpret_cast<const unsigned char *>(secret.data());
  const std::size_t message_size = sizeof(size_be) + address_size +
    sizeof(key_be) + sizeof(minute_be);
  crypto_auth_hmacsha256(out, message_in, message_size, key_in);

  return (uint32_t(out[0]) << 24) | (uint32_t(out[1]) << 16) |
         (uint32_t(out[2]) << 8) | uint32_t(out[3]);
}

uint32_t
MakeTrafficCookie(
  std::span<const std::byte, TRAFFIC_COOKIE_SECRET_SIZE> secret,
  SocketAddress address, uint64_t key, int64_t minute) noexcept
{
  const uint32_t cookie = HashTrafficCookie(secret, address, key, minute);
  /* zero means "no cookie" on the wire */
  return cookie == 0 ? 1 : cookie;
}

bool
CheckTrafficCookie(
  std::span<const std::byte, TRAFFIC_COOKIE_SECRET_SIZE> secret,
  uint32_t cookie, SocketAddress address, uint64_t key,
  int64_t minute) noexcept
{
  if (cookie == 0)
    return false;

  return cookie == MakeTrafficCookie(secret, address, key, minute) ||
         cookie == MakeTrafficCookie(secret, address, key, minute - 1);
}
