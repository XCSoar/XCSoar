// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Protocol.hpp"
#include "Geo/GeoPoint.hpp"

#include <fmt/format.h>

using std::string_view_literals::operator""sv;

namespace LiveTrack24 {

static std::string
AppPrefix(std::string_view command, const AppInfo &app)
{
  return fmt::format("/api/t/lt/{}/{}/{}/{}", command, Escape(app.key),
                     Escape(app.version), Escape(app.device_id));
}

std::string
LoginPath(const AppInfo &app, std::string_view token,
          std::string_view username)
{
  return fmt::format("{}/0/0/{}/{}", AppPrefix("getUserID"sv, app),
                     token, Escape(username));
}

/* the vehicle is described by the app (profile 99) */
static constexpr unsigned PROFILE = 99;

static std::string
SessionPrefix(std::string_view command, const AppInfo &app,
              const Session &session, unsigned packet_id)
{
  return fmt::format("{}/{}/{}/{}/{}/{}/{}", AppPrefix(command, app),
                     session.id, session.user, session.token,
                     session.privacy, PROFILE, packet_id);
}

std::string
TrackPath(const AppInfo &app, const Session &session, unsigned packet_id,
          const Fix &fix, const TrackInfo *info)
{
  const auto time = std::chrono::system_clock::to_time_t(fix.time);
  std::string path = fmt::format("{}/{}/{:.6f}/{:.6f}/{}/{}/{}",
                                 SessionPrefix("track"sv, app, session,
                                               packet_id),
                                 time,
                                 fix.location.latitude.Degrees(),
                                 fix.location.longitude.Degrees(),
                                 fix.altitude, fix.speed, fix.course);

  if (info != nullptr)
    path += fmt::format("/{}:{}:{}", unsigned(info->category),
                        Escape(info->vehicle_name),
                        Escape(info->device_model));

  return path;
}

std::string
TrackEndPath(const AppInfo &app, const Session &session,
             unsigned packet_id, TrackEndStatus status)
{
  /* the "1" is "submit the track" (sbm) */
  return fmt::format("{}/{}/1", SessionPrefix("trackEnd"sv, app, session,
                                              packet_id),
                     unsigned(status));
}

/* issued by LiveTrack24 for the application name "XCSoar".  The
   secret ships inside every build, so LiveTrack24 treats it as an
   application identifier, not as a secret; distribution builds use
   the same key. */
static constexpr Service SERVICE{
  "LiveTrack24",
  "https://t2.livetrack24.com",
  false,
  LoginPath,
  TrackPath,
  TrackEndPath,
  "PHE49Y",
  "TET4PBJOWMpYY5eVYayfk6KH3eTlFPXZ3PXOBlmH9sEKI4PutWsez1FvhygZyBw",
};

const Service &
GetService() noexcept
{
  return SERVICE;
}

} // namespace LiveTrack24
