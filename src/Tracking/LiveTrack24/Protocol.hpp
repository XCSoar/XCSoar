// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Tracking/LiveTracking/Protocol.hpp"

/*
 * LiveTracking API v2, see
 * https://www.livetrack24.com/doc/api/livetracking/LiveTrackingAPIv2.html
 *
 * The types, the token, the reply format, the client and the session
 * logic are shared with the other services (see Tracking/LiveTracking/).
 * This namespace only has what is specific to LiveTrack24: its
 * requests are GET paths.
 */
namespace LiveTrack24 {

/* the shared types, as LiveTrack24::Session, LiveTrack24::Fix etc. */
using namespace LiveTracking;

/** The path of the getUserID request, which logs in. */
std::string
LoginPath(const AppInfo &app, std::string_view token,
          std::string_view username);

/** The path of a track request; @p info only on packet 1. */
std::string
TrackPath(const AppInfo &app, const Session &session, unsigned packet_id,
          const Fix &fix, const TrackInfo *info);

/** The path of the trackEnd request, after landing. */
std::string
TrackEndPath(const AppInfo &app, const Session &session,
             unsigned packet_id, TrackEndStatus status);

/** LiveTrack24 for the shared #Client and #Glue. */
[[gnu::const]]
const Service &
GetService() noexcept;

} // namespace LiveTrack24
