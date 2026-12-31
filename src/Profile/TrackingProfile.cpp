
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
 * Loads LiveTrack24 settings.
 */
static void
Load(const ProfileMap &map,
     LiveTracking::Settings &settings)
{
  map.Get(ProfileKeys::LiveTrack24Enabled, settings.enabled);

  map.Get(ProfileKeys::LiveTrack24Username, settings.username);
  map.Get(ProfileKeys::LiveTrack24Password, settings.password);

  map.Get(ProfileKeys::LiveTrack24TrackingInterval, settings.interval);
  map.GetEnum(ProfileKeys::LiveTrack24TrackingVehicleType,
              settings.vehicleType);
  map.Get(ProfileKeys::LiveTrack24TrackingVehicleName,
          settings.vehicle_name);
  map.GetEnum(ProfileKeys::LiveTrack24Privacy, settings.privacy);
  map.Get(ProfileKeys::LiveTrack24AskStatus, settings.ask_status);
  map.Get(ProfileKeys::LiveTrack24DeviceID, settings.device_id);
}

/**
 * Loads Loctome settings using its own profile keys.  This must not
 * use the LiveTracking::Settings overload because Loctome and
 * LiveTrack24 share that settings type.
 */
static void
LoadLoctome(const ProfileMap &map, Loctome::Settings &settings)
{
  map.Get(ProfileKeys::LoctomeEnabled, settings.enabled);
  map.Get(ProfileKeys::LoctomeUsername, settings.username);
  map.Get(ProfileKeys::LoctomePassword, settings.password);
  map.Get(ProfileKeys::LoctomeTrackingInterval, settings.interval);
  map.Get(ProfileKeys::LoctomeStartDistance, settings.start_distance);
  if (settings.start_distance < LiveTracking::START_DISTANCE_MIN ||
      settings.start_distance > LiveTracking::START_DISTANCE_MAX)
    settings.start_distance = LiveTracking::START_DISTANCE_DEFAULT;
  if (!map.GetEnum(ProfileKeys::LoctomeTrackingVehicleType,
                   settings.vehicleType) ||
      unsigned(settings.vehicleType) >=
        unsigned(Loctome::Settings::VehicleType::COUNT))
    settings.vehicleType = Loctome::Settings::VehicleType::GLIDER;

  map.Get(ProfileKeys::LoctomeTrackingVehicleName,
          settings.vehicle_name);

  if (!map.GetEnum(ProfileKeys::LoctomePrivacy, settings.privacy) ||
      unsigned(settings.privacy) >=
        unsigned(Loctome::Settings::Privacy::COUNT))
    settings.privacy = Loctome::Settings::Privacy::PUBLIC;
  map.Get(ProfileKeys::LoctomeAskStatus, settings.ask_status);
  map.Get(ProfileKeys::LoctomeDeviceID, settings.device_id);
}

static void Load(const ProfileMap &map,
                 PureTrack::Settings &settings) {
  map.Get(ProfileKeys::PureTrackEnabled, settings.enabled);
  map.Get(ProfileKeys::PureTrackInsertEndpoint, settings.endpoint);
  if (settings.endpoint.empty())
    settings.endpoint = PureTrack::Settings::DEFAULT_ENDPOINT;
  map.Get(ProfileKeys::PureTrackInsertInterval, settings.interval);
  if (settings.interval == 0)
    settings.interval = PureTrack::Settings::DEFAULT_INTERVAL;

  map.Get(ProfileKeys::PureTrackInsertDeviceID, settings.device_id);
  map.Get(ProfileKeys::PureTrackInsertLabel, settings.label);
  map.Get(ProfileKeys::PureTrackInsertRego, settings.rego);
  /* Validate the profile integer before converting it to uint8_t. */
  int vehicle_type;
  if (map.Get(ProfileKeys::PureTrackInsertVehicleType, vehicle_type)) {
    if (vehicle_type < 0 ||
        vehicle_type >= int(PureTrack::Settings::VehicleType::COUNT))
      vehicle_type = int(PureTrack::Settings::VehicleType::GLIDER);
    settings.vehicle_type =
      static_cast<PureTrack::Settings::VehicleType>(vehicle_type);
  }
  if (settings.vehicle_type >= PureTrack::Settings::VehicleType::COUNT)
    settings.vehicle_type = PureTrack::Settings::VehicleType::GLIDER;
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
  Load(map, settings.livetrack24);
  LoadLoctome(map, settings.loctome);
  Load(map, settings.puretrack);
}

/**
 * Initializes a live tracking device ID if it does not exist.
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

void
Profile::InitPureTrackDeviceID(ProfileMap &map)
{
  /* Regenerate also when the stored value is empty (e.g. the pilot
     cleared the Device ID field in the settings panel). */
  const char *existing = map.Get(ProfileKeys::PureTrackInsertDeviceID);
  if (existing != nullptr && *existing == '\0')
    map.Remove(ProfileKeys::PureTrackInsertDeviceID);

  InitDeviceID(map, ProfileKeys::PureTrackInsertDeviceID);
}

#endif /* HAVE_TRACKING */
