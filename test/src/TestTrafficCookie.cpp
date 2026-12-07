// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Cloud/TrafficCookie.hpp"
#include "net/IPv4Address.hxx"
#include "TestUtil.hpp"

#include <array>

static void
TestCookie()
{
  std::array<std::byte, TRAFFIC_COOKIE_SECRET_SIZE> secret{};
  for (std::size_t i = 0; i < secret.size(); ++i)
    secret[i] = std::byte(0x10 + i);

  const IPv4Address here(1, 2, 3, 4, 5597);
  const IPv4Address other(5, 6, 7, 8, 5597);
  constexpr uint64_t key = 0x123456789abcdef0ULL;
  constexpr int64_t minute = 1000;

  const uint32_t cookie = MakeTrafficCookie(secret, here, key, minute);
  ok1(cookie != 0);
  ok1(CheckTrafficCookie(secret, cookie, here, key, minute));
  ok1(!CheckTrafficCookie(secret, cookie, other, key, minute));
  ok1(CheckTrafficCookie(secret, cookie, here, key, minute + 1));
  ok1(!CheckTrafficCookie(secret, cookie, here, key, minute + 2));
  ok1(!CheckTrafficCookie(secret, 0, here, key, minute));
}

int
main()
{
  plan_tests(6);
  TestCookie();
  return exit_status();
}
