// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TrackingVehicleChoices.hpp"
#include "Language/Language.hpp"
#include "Tracking/LiveTracking/Settings.hpp"

#include <iterator>

const StaticEnumChoice tracking_vehicle_type_list[] = {
  { LiveTracking::Settings::VehicleType::GLIDER, N_("Glider") },
  { LiveTracking::Settings::VehicleType::PARAGLIDER, N_("Paraglider") },
  { LiveTracking::Settings::VehicleType::POWERED_AIRCRAFT,
    N_("Powered aircraft") },
  { LiveTracking::Settings::VehicleType::HOT_AIR_BALLOON,
    N_("Hot-air balloon") },
  { LiveTracking::Settings::VehicleType::HANGGLIDER_FLEX,
    N_("Hangglider (Flex/FAI1)") },
  { LiveTracking::Settings::VehicleType::HANGGLIDER_RIGID,
    N_("Hangglider (Rigid/FAI5)") },
  nullptr,
};

const StaticEnumChoice loctome_vehicle_type_list[] = {
  { LiveTracking::Settings::VehicleType::GLIDER, N_("Glider") },
  { LiveTracking::Settings::VehicleType::PARAGLIDER, N_("Paraglider") },
  { LiveTracking::Settings::VehicleType::POWERED_AIRCRAFT,
    N_("Powered aircraft") },
  { LiveTracking::Settings::VehicleType::HOT_AIR_BALLOON,
    N_("Hot-air balloon") },
  { LiveTracking::Settings::VehicleType::HANGGLIDER_FLEX,
    N_("Hangglider (Flex/FAI1)") },
  { LiveTracking::Settings::VehicleType::HANGGLIDER_RIGID,
    N_("Hangglider (Rigid/FAI5)") },
  { LiveTracking::Settings::VehicleType::HIKE_AND_FLY,
    N_("Hike And Fly") },
  nullptr,
};

static_assert(std::size(tracking_vehicle_type_list) - 1 ==
              unsigned(LiveTracking::Settings::VehicleType::HIKE_AND_FLY));

static_assert(std::size(loctome_vehicle_type_list) - 1 ==
              unsigned(LiveTracking::Settings::VehicleType::COUNT));
