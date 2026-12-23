// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Protocol.hpp"
#include "Tracking/LiveTracking/Glue.hpp"

namespace LiveTrack24 {

/** The session logic is shared, see LiveTracking::Glue. */
class Glue final : public LiveTracking::Glue {
public:
  explicit Glue(CurlGlobal &curl) noexcept
    :LiveTracking::Glue(curl, GetService()) {}
};

} // namespace LiveTrack24
