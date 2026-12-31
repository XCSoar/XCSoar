// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Tracking/LiveTracking/Protocol.hpp"

/*
 * The Loctome tracking protocol.
 *
 * Every request is an HTTP POST of an application/x-www-form-urlencoded
 * body to the one URL https://ts.loctome.com/xcsoar (see
 * LiveTracking::Client); the kind of request is the "action"
 * parameter.  Parameters, in the order they are sent:
 *
 *   all requests   action, app_key, app_version, device_id
 *
 *   login          session_id (always 0), token, username
 *
 *   track_start    session_id, username, token, privacy, profile (99),
 *   (first point)  packet_id (1), timestamp, latitude, longitude,
 *                  altitude, speed, course, vehicle_type,
 *                  vehicle_name, device_model
 *
 *   track          session_id, username, token, privacy, profile (99),
 *   (next points)  packet_id, timestamp, latitude, longitude,
 *                  altitude, speed, course, vehicle_type
 *
 *   track_end      session_id, username, token, privacy, profile (99),
 *                  packet_id, status (see TrackEndStatus), submit (1)
 *
 * Units: timestamp is Unix time in seconds, latitude and longitude are
 * degrees with 6 decimals, altitude is metres MSL, speed is km/h and
 * course is degrees from north.
 *
 * The types, the token (see MakeToken()), the reply format (see
 * ParseReply()), the client and the session logic are those of the
 * LiveTracking API v2 and are shared with LiveTrack24 (see
 * Tracking/LiveTracking/).  This namespace only has what is specific
 * to Loctome: its requests are POST forms instead of paths.
 */
namespace Loctome {

/* the shared types, as Loctome::Session, Loctome::Fix etc. */
using namespace LiveTracking;

/** The POST body of the login request. */
std::string
LoginBody(const AppInfo &app, std::string_view token,
          std::string_view username);

/**
 * The POST body of a track request; @p info only on packet 1, which
 * makes it a track_start request.
 */
std::string
TrackBody(const AppInfo &app, const Session &session, unsigned packet_id,
          const Fix &fix, const TrackInfo *info);

/** The POST body of the track_end request, after landing. */
std::string
TrackEndBody(const AppInfo &app, const Session &session,
             unsigned packet_id, TrackEndStatus status);

/** Loctome for the shared #Client and #Glue. */
[[gnu::const]]
const Service &
GetService() noexcept;

} // namespace Loctome
