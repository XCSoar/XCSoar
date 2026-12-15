// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Radio/RadioFrequency.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

/**
 * Encoder/decoder for the Garmin "$PGRMC" COM-radio sentence set spoken
 * by the GTR 200/205/225 series.
 *
 * Protocol specification:
 * - Garmin GTR 205x Installation Manual 190-02766-21, section 8.2
 *   "RS-232 NMEA Data Format" (public PDF:
 *   https://static.garmin.com/pumac/190-02766-21_03.pdf)
 *   - set active/standby: $PGRMC00 / $PGRMC01 (bare) and
 *     $PGRMC15 / $PGRMC16 (with 4-char station id + type char)
 *   - status output: $PGRMC01 "m k m k a s h h o o" at 1 Hz
 *   - keypad: $PGRMC19 ("F" flip-flop, "M" monitor)
 * - SD-Link developer portal (BLE adapter speaking the same format,
 *   MIT-licensed examples and test vectors):
 *   https://sdlink.de/en/developer/#integration
 * Do not copy the manual's tables verbatim; the prose below is our own.
 *
 * Unlike NMEA 0183 these sentences have no asterisk before the checksum:
 * "$PGRMC" + class + two-digit id + data + two "encoded hex" checksum
 * characters + CR LF.  The checksum is the *sum* (not XOR) of the
 * message identifier and data characters (everything after "$PGRMC")
 * modulo 256, each nibble encoded as (nibble + 0x30), i.e. characters
 * in the range 0x30..0x3F.  Verified against the published test vector
 * "$PGRMC16XWN3EDDF1=;" (sum 0x2DB -> 0xDB -> "=;").
 */
namespace GTR205 {

static constexpr std::string_view PREFIX = "$PGRMC";

/**
 * The PGRMC checksum: sum of the message id and data characters
 * (everything after "$PGRMC") modulo 256.
 */
[[nodiscard]] constexpr uint8_t
Checksum(std::string_view body) noexcept
{
  uint8_t sum = 0;
  for (char ch : body)
    sum += static_cast<uint8_t>(ch);
  return sum;
}

/** Encode a checksum byte as two characters (high nibble first). */
constexpr void
EncodeChecksum(uint8_t checksum, char *dest) noexcept
{
  dest[0] = static_cast<char>((checksum >> 4) + 0x30);
  dest[1] = static_cast<char>((checksum & 0x0F) + 0x30);
}

/**
 * Append the two checksum characters (no asterisk) to a "$PGRMC"
 * sentence of the given length.
 *
 * @param begin points at the leading '$'
 * @param length length of the sentence so far
 * @return pointer past the appended checksum
 */
inline char *
AppendChecksum(char *begin, std::size_t length) noexcept
{
  EncodeChecksum(Checksum(std::string_view{begin + 6, length - 6}),
                 begin + length);
  return begin + length + 2;
}

/**
 * Verify the trailing two-character checksum of a complete "$PGRMC"
 * sentence (without CR LF).
 */
[[nodiscard]] constexpr bool
VerifyChecksum(std::string_view sentence) noexcept
{
  if (sentence.size() < PREFIX.size() + 2 + 2 ||
      !sentence.starts_with(PREFIX))
    return false;
  /* the class character 'C' is not part of the checksum */

  const auto body = sentence.substr(PREFIX.size(),
                                     sentence.size() - PREFIX.size() - 2);
  const uint8_t expected = Checksum(body);
  return sentence[sentence.size() - 2] ==
      static_cast<char>((expected >> 4) + 0x30) &&
    sentence[sentence.size() - 1] ==
      static_cast<char>((expected & 0x0F) + 0x30);
}

/**
 * Encode a frequency into the GTR character triple: MHz char
 * (MHz - 0x30), 25 kHz-step char (kHz/25 + 0x30) and 8.33 kHz offset
 * character ('0'..'3' for .000/.005/.010/.015).
 */
constexpr void
FormatFrequency(RadioFrequency freq, char &m, char &k, char &o) noexcept
{
  const unsigned khz = freq.GetKiloHertz();
  m = static_cast<char>(khz / 1000 - 0x30);
  k = static_cast<char>((khz % 1000) / 25 + 0x30);
  o = static_cast<char>('0' + (khz % 25) / 5);
}

/**
 * Decode the GTR frequency triple.  Returns false (and leaves #out
 * undefined) if the characters are out of range or decode to a
 * frequency that RadioFrequency considers invalid.
 */
constexpr bool
ParseFrequency(char m, char k, char o, RadioFrequency &out) noexcept
{
  /* the MHz character encodes (MHz - 0x30), so decoding adds 0x30 back
     (e.g. 'G' = 0x47 -> 0x77 = 119 MHz) */
  const unsigned mhz = static_cast<uint8_t>(m) + 0x30u;
  const unsigned k25 = static_cast<uint8_t>(k) - 0x30u;
  const unsigned off = static_cast<uint8_t>(o) - '0';

  if (mhz < 118 || mhz > 136 || k25 > 39 || off > 3)
    return false;

  out.SetKiloHertz(mhz * 1000 + k25 * 25 + off * 5);
  return out.IsDefined();
}

/**
 * Format a "set frequency" sentence ("$PGRMC" + id + m k mode offset)
 * without the checksum.  id is "00" for the active and "01" for the
 * standby frequency.
 *
 * @return pointer past the data, or nullptr if the frequency is not
 * defined
 */
inline char *
FormatSetFrequency(char *buffer, std::string_view id, RadioFrequency freq,
                   char mode) noexcept
{
  if (!freq.IsDefined() || id.size() != 2)
    return nullptr;

  char *p = buffer;
  for (char ch : PREFIX)
    *p++ = ch;
  for (char ch : id)
    *p++ = ch;

  char m, k, o;
  FormatFrequency(freq, m, k, o);
  *p++ = m;
  *p++ = k;
  *p++ = mode;
  *p++ = o;
  return p;
}

/** Decoded "$PGRMC01" COM transceiver status. */
struct ComStatus {
  RadioFrequency active_frequency = RadioFrequency::Null();
  RadioFrequency standby_frequency = RadioFrequency::Null();
  /** 'I'ntercom, 'R'x, 'M'onitor, 'T'x, 'S'tuck mic, 'F'ailure */
  char mode = 0;
  /** squelch setting 0..3 */
  unsigned squelch = 0;
  /** true if the channel spacing is 8.33 kHz ("83") rather than 25 kHz */
  bool spacing_833 = false;
};

/**
 * Parse the data part of a "$PGRMC01" status sentence (everything after
 * the "01", i.e. "m k m k a s h h o o" - 10 characters: active m k,
 * standby m k, mode, squelch, spacing, then the two 8.33 kHz offsets).
 */
constexpr bool
ParseStatus(std::string_view data, ComStatus &out) noexcept
{
  if (data.size() != 10)
    return false;

  RadioFrequency active, standby;
  if (!ParseFrequency(data[0], data[1], data[8], active) ||
      !ParseFrequency(data[2], data[3], data[9], standby))
    return false;

  out.active_frequency = active;
  out.standby_frequency = standby;
  out.mode = data[4];
  out.squelch = static_cast<uint8_t>(data[5]) - '0';
  out.spacing_833 = data.substr(6, 2) == "83";
  return true;
}

} // namespace GTR205
