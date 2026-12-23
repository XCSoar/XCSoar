// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>

namespace LiveTracking {

typedef uint32_t UserID;
typedef uint32_t SessionID;

/**
 * Generates a random, non-zero session id.
 *
 * Throws if the system has no source of randomness.
 */
SessionID
GenerateSessionID();

} // namespace LiveTracking
