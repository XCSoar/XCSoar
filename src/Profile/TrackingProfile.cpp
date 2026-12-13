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

#ifdef HAVE_TRACKING

namespace Profile {
static void Load(const ProfileMap &map, CloudSettings &settings) {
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

static void Load(const ProfileMap &map,
                 SkyLinesTracking::Settings &settings) {
  map.Get(ProfileKeys::SkyLinesTrackingEnabled, settings.enabled);
  map.Get(ProfileKeys::SkyLinesRoaming, settings.roaming);
  map.Get(ProfileKeys::SkyLinesTrackingInterval, settings.interval);
  map.Get(ProfileKeys::SkyLinesTrafficEnabled, settings.traffic_enabled);
  map.Get(ProfileKeys::SkyLinesNearTrafficEnabled, settings.near_traffic_enabled);

  const char *key = map.Get(ProfileKeys::SkyLinesTrackingKey);
  if (key != nullptr)
    ParseIntegerTo(key, settings.key, 16);
}

static void Load(const ProfileMap &map,
                 LiveTrack24::Settings &settings) {
  map.Get(ProfileKeys::LiveTrack24Enabled, settings.enabled);

  map.Get(ProfileKeys::LiveTrack24Username, settings.username);
  map.Get(ProfileKeys::LiveTrack24Password, settings.password);

  map.Get(ProfileKeys::LiveTrack24TrackingInterval, settings.interval);
  map.GetEnum(ProfileKeys::LiveTrack24TrackingVehicleType, settings.vehicleType);
  map.Get(ProfileKeys::LiveTrack24TrackingVehicleName, settings.vehicle_name);
  map.GetEnum(ProfileKeys::LiveTrack24Privacy, settings.privacy);
  map.Get(ProfileKeys::LiveTrack24AskStatus, settings.ask_status);
  map.Get(ProfileKeys::LiveTrack24DeviceID, settings.device_id);
}

static void Load(const ProfileMap &map,
                 PureTrack::Settings &settings) {
  map.Get(ProfileKeys::PureTrackEnabled, settings.enabled);
  map.Get(ProfileKeys::PureTrackInsertEndpoint, settings.endpoint);
  map.Get(ProfileKeys::PureTrackInsertInterval, settings.interval);
  if (settings.interval == 0)
    settings.interval = PureTrack::Settings::DEFAULT_INTERVAL;

  map.Get(ProfileKeys::PureTrackInsertAppKey, settings.app_key);
  map.Get(ProfileKeys::PureTrackInsertDeviceID, settings.device_id);
  map.Get(ProfileKeys::PureTrackInsertLabel, settings.label);
  map.Get(ProfileKeys::PureTrackInsertRego, settings.rego);
  map.GetEnum(ProfileKeys::PureTrackInsertVehicleType, settings.vehicle_type);
  if (settings.vehicle_type >= PureTrack::Settings::VehicleType::COUNT)
    settings.vehicle_type = PureTrack::Settings::VehicleType::GLIDER;
}
}

void
Profile::Load(const ProfileMap &map, TrackingSettings &settings)
{
  Load(map, settings.skylines);
  Load(map, settings.cloud);
  Load(map, settings.livetrack24);
  Load(map, settings.puretrack);
}

void
Profile::InitLiveTrack24DeviceID(ProfileMap &map)
{
  if (map.Get(ProfileKeys::LiveTrack24DeviceID) != nullptr)
    return;

  /* 16 random hexadecimal digits, derived from no hardware number */
  std::random_device random;
  const uint64_t id = (uint64_t(random()) << 32) | random();
  map.Set(ProfileKeys::LiveTrack24DeviceID,
          fmt::format("{:016x}", id).c_str());
}

void
Profile::InitPureTrackDeviceID(ProfileMap &map)
{
  if (map.Get(ProfileKeys::PureTrackInsertDeviceID) != nullptr)
    return;

  /* 16 random hexadecimal digits, derived from no hardware number */
  std::random_device random;
  const uint64_t id = (uint64_t(random()) << 32) | random();
  map.Set(ProfileKeys::PureTrackInsertDeviceID,
          fmt::format("{:016x}", id).c_str());
}

#endif /* HAVE_TRACKING */
