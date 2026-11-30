// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>

class DeviceDescriptor;
struct Declaration;
struct Waypoint;
struct NMEAInfo;

namespace ExternalLogger {

/**
 * The logger's own fix, not a fix merged from another GPS.
 * A location with no quality sentence still counts.
 */
[[gnu::pure]] bool
LoggerHasFix(const NMEAInfo &info) noexcept;

/**
 * @param confirm Ask before each logger. A saved option passes
 * false and reports success without that question. Loggers that
 * have no GPS fix are left alone in that case, and a missing
 * logger stays quiet.
 * @param attempted Device indices already asked. Bits are set as
 * each logger is asked. A logger without a fix, and an LXNAV whose
 * FLARM behind it has not spoken yet, stay clear. Null for the
 * manual button.
 * @return true when a logger accepted the declaration
 */
bool
Declare(const Declaration &decl, const Waypoint *home,
        bool confirm = true, unsigned *attempted = nullptr);

/**
 * Caller is responsible for calling DeviceDescriptor::Borrow() and
 * DeviceDescriptor::Return().
 */
void DownloadFlightFrom(DeviceDescriptor &device);
} // namespace ExternalLogger
