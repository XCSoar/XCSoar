
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TrackingProfile.hpp"
#include "Map.hpp"
#include "Keys.hpp"
#include "Tracking/TrackingSettings.hpp"
#include "util/NumberParser.hxx"

#include <fmt/format.h>

#include <cstdint>
#include <random>
#include <string_view>

#ifdef HAVE_TRACKING

namespace Profile {

/**
 * Loads Cloud settings.
 */
static void
Load(const ProfileMap &map, CloudSettings &settings)
{
  bool bvalue;

  settings.enabled = map.Get(ProfileKeys::CloudEnabled, bvalue)
    ? (bvalue ? TriState::TRUE : TriState::FALSE)
    : TriState::UNKNOWN;

  map.Get(ProfileKeys::CloudShowTraffic, settings.show_traffic);
  map.Get(ProfileKeys::CloudShowThermals, settings.show_thermals);
  map.Get(ProfileKeys::CloudForwardToOGN, settings.forward_to_ogn);
  map.Get(ProfileKeys::CloudRoaming, settings.roaming);

  if (!map.Get(ProfileKeys::CloudHost, settings.host) ||
      settings.host.empty())
    settings.host = CloudSettings::DEFAULT_HOST;

  unsigned port = 0;

  if (!map.Get(ProfileKeys::CloudPort, port) ||
      port == 0 || port > 65535u)
    settings.port = CloudSettings::DEFAULT_PORT;
  else
    settings.port = port;

  const char *key = map.Get(ProfileKeys::CloudKey);

  if (key != nullptr)
    ParseIntegerTo(key, settings.key, 16);

  settings.own_flarm_ids =
    CloudSettings::ParseOwnFlarmIds(map.Get(ProfileKeys::CloudOwnFlarmId));
}

/**
 * Loads SkyLines Tracking settings.
 */
static void
Load(const ProfileMap &map,
     SkyLinesTracking::Settings &settings)
{
  map.Get(ProfileKeys::SkyLinesTrackingEnabled, settings.enabled);
  map.Get(ProfileKeys::SkyLinesRoaming, settings.roaming);
  map.Get(ProfileKeys::SkyLinesTrackingInterval, settings.interval);
  map.Get(ProfileKeys::SkyLinesTrafficEnabled, settings.traffic_enabled);
  map.Get(ProfileKeys::SkyLinesNearTrafficEnabled,
          settings.near_traffic_enabled);

  const char *key = map.Get(ProfileKeys::SkyLinesTrackingKey);

  if (key != nullptr)
    ParseIntegerTo(key, settings.key, 16);
}

/**
 * The profile keys of one LiveTracking service.
 */
struct LiveTrackingKeys {
  std::string_view enabled;
  std::string_view username;
  std::string_view password;
  std::string_view interval;
  std::string_view vehicle_type;
  std::string_view vehicle_name;
  std::string_view privacy;
  std::string_view ask_status;
  std::string_view device_id;
};

/**
 * LiveTrack24 profile keys.
 */
static constexpr LiveTrackingKeys LIVETRACK24_KEYS{
  ProfileKeys::LiveTrack24Enabled,
  ProfileKeys::LiveTrack24Username,
  ProfileKeys::LiveTrack24Password,
  ProfileKeys::LiveTrack24TrackingInterval,
  ProfileKeys::LiveTrack24TrackingVehicleType,
  ProfileKeys::LiveTrack24TrackingVehicleName,
  ProfileKeys::LiveTrack24Privacy,
  ProfileKeys::LiveTrack24AskStatus,
  ProfileKeys::LiveTrack24DeviceID,
};

/**
 * Loctome profile keys.
 */
static constexpr LiveTrackingKeys LOCTOME_KEYS{
  ProfileKeys::LoctomeEnabled,
  ProfileKeys::LoctomeUsername,
  ProfileKeys::LoctomePassword,
  ProfileKeys::LoctomeTrackingInterval,
  ProfileKeys::LoctomeTrackingVehicleType,
  ProfileKeys::LoctomeTrackingVehicleName,
  ProfileKeys::LoctomePrivacy,
  ProfileKeys::LoctomeAskStatus,
  ProfileKeys::LoctomeDeviceID,
};

/**
 * Loads settings for any LiveTracking service.
 */
template<typename T>
static void
LoadLiveTracking(const ProfileMap &map,
                 T &settings,
                 const LiveTrackingKeys &keys)
{
  map.Get(keys.enabled, settings.enabled);

  map.Get(keys.username, settings.username);
  map.Get(keys.password, settings.password);

  map.Get(keys.interval, settings.interval);
  map.GetEnum(keys.vehicle_type, settings.vehicleType);
  map.Get(keys.vehicle_name, settings.vehicle_name);
  map.GetEnum(keys.privacy, settings.privacy);
  map.Get(keys.ask_status, settings.ask_status);
  map.Get(keys.device_id, settings.device_id);
}

/**
 * Stores a random device id under key, unless there is one.
 */
static void
InitDeviceID(ProfileMap &map, std::string_view key)
{
  if (map.Get(key) != nullptr)
    return;

  /* 16 random hexadecimal digits, derived from no hardware number */
  std::random_device random;
  const uint64_t id = (uint64_t(random()) << 32) | random();

  map.Set(key, fmt::format("{:016x}", id).c_str());
}

} // namespace Profile

/**
 * Loads all Tracking settings.
 */
void
Profile::Load(const ProfileMap &map, TrackingSettings &settings)
{
  Load(map, settings.skylines);
  Load(map, settings.cloud);

  LoadLiveTracking(map, settings.livetrack24, LIVETRACK24_KEYS);
  LoadLiveTracking(map, settings.loctome, LOCTOME_KEYS);
}

/**
 * Initializes LiveTrack24 device ID.
 */
void
Profile::InitLiveTrack24DeviceID(ProfileMap &map)
{
  InitDeviceID(map, ProfileKeys::LiveTrack24DeviceID);
}

/**
 * Initializes Loctome device ID.
 */
void
Profile::InitLoctomeDeviceID(ProfileMap &map)
{
  InitDeviceID(map, ProfileKeys::LoctomeDeviceID);
}

#endif /* HAVE_TRACKING */
