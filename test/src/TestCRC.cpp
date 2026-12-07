// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "util/CRC8.hpp"
#include "util/CRC16CCITT.hpp"
#include "TestUtil.hpp"

static void
TestCRC8()
{
  uint8_t msg[] = {0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09};
  auto crc = UpdateCRC8(std::as_bytes(std::span{msg}), std::byte{0xFF});
  ok1(crc == std::byte{0x6A});

  crc = UpdateCRC8(std::byte{0x01},std::byte{0xFF});
  crc = UpdateCRC8(std::byte{0x02},crc);
  crc = UpdateCRC8(std::byte{0x03},crc);
  ok1(crc == std::byte{0x6C});
}

static void
TestCRC16()
{
  // XModem
  ok1(UpdateCRC16CCITT("123456789", 9, 0) == 0x31C3);

  // CCITT
  ok1(UpdateCRC16CCITT("123456789", 9, 0xFFFF) == 0x29B1);
}

int main()
{
  plan_tests(2 + 2);

  TestCRC8();
  TestCRC16();

  return exit_status();
}
