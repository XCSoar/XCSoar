// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Tracking.hpp"
#include "MetaTable.hxx"
#include "Util.hxx"
#include "util/StringAPI.hxx"
#include "util/TriState.hpp"
#include "Interface.hpp"

extern "C" {
#include <lauxlib.h>
}

#include <cmath>
#include <limits>

static int
l_tracking_index(lua_State *L)
{
  const TrackingSettings &settings =
    CommonInterface::GetComputerSettings().tracking;
  const char *name = lua_tostring(L, 2);
  if (name == nullptr)
    return 0;
  else if (StringIsEqual(name, "skylines_enabled")) {
    Lua::Push(L, settings.skylines.enabled);
  } else if (StringIsEqual(name, "skylines_roaming")) {
    Lua::Push(L, settings.skylines.roaming);
  } else if (StringIsEqual(name, "skylines_interval")) {
    Lua::Push(L, (lua_Integer)settings.skylines.interval);
  } else if (StringIsEqual(name, "skylines_traffic_enabled")) {
    /* Track friends, downloads the position of your
       friends live from the SkyLines server. */
    Lua::Push(L, settings.skylines.traffic_enabled);
  } else if (StringIsEqual(name, "skylines_near_traffic_enabled")) {
    /* Show nearby traffic, downloads the position
       of your nearby traffic live from the SkyLines server. */
    Lua::Push(L, settings.skylines.near_traffic_enabled);
  } else if (StringIsEqual(name, "cloud_enabled")) {
    Lua::Push(L, settings.cloud.enabled == TriState::TRUE);
  } else if (StringIsEqual(name, "cloud_show_traffic")) {
    Lua::Push(L, settings.cloud.show_traffic);
  } else if (StringIsEqual(name, "cloud_show_thermals")) {
    Lua::Push(L, settings.cloud.show_thermals);
  } else if (StringIsEqual(name, "cloud_roaming")) {
    Lua::Push(L, settings.cloud.roaming);
  } else if (StringIsEqual(name, "livetrack24_enabled")) {
    Lua::Push(L, settings.livetrack24.enabled);
  } else if (StringIsEqual(name, "livetrack24_interval")) {
    Lua::Push(L, (lua_Integer)settings.livetrack24.interval);
  } else if (StringIsEqual(name, "livetrack24_vehicle_name")) {
    Lua::Push(L, settings.livetrack24.vehicle_name.c_str());
  } else if (StringIsEqual(name, "loctome_enabled")) {
    Lua::Push(L, settings.loctome.enabled);
  } else if (StringIsEqual(name, "loctome_interval")) {
    Lua::Push(L, (lua_Integer)settings.loctome.interval);
  } else if (StringIsEqual(name, "loctome_vehicle_name")) {
    Lua::Push(L, settings.loctome.vehicle_name.c_str());
  } else
    return 0;

  return 1;
}

static int
l_tracking_enable_skylines(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.skylines.enabled = true;

  return 0;
}

static int
l_tracking_disable_skylines(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.skylines.enabled = false;

  return 0;
}

static int
l_tracking_set_skylines_interval(lua_State *L)
{
  if (lua_gettop(L) != 1)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.skylines.interval = luaL_checknumber(L, 1);

  return 0;
}

static int
l_tracking_enable_skylines_traffic(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.skylines.traffic_enabled = true;

  return 0;
}

static int
l_tracking_disable_skylines_traffic(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.skylines.traffic_enabled = false;

  return 0;
}

static int
l_tracking_enable_skylines_neartraffic(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.skylines.near_traffic_enabled = true;

  return 0;
}

static int
l_tracking_disable_skylines_neartraffic(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.skylines.near_traffic_enabled = false;

  return 0;
}

static int
l_tracking_enable_livetrack24(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.livetrack24.enabled = true;

  return 0;
}

static int
l_tracking_disable_livetrack24(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.livetrack24.enabled = false;

  return 0;
}

static int
l_tracking_set_livetrack24_interval(lua_State *L)
{
  if (lua_gettop(L) != 1)
    return luaL_error(L, "Invalid parameters");

  const lua_Number interval = luaL_checknumber(L, 1);
  if (!std::isfinite(interval) || interval < 0 ||
      interval > std::numeric_limits<unsigned>::max())
    return luaL_argerror(L, 1,
                         "interval must be finite and within unsigned range");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.livetrack24.interval = (unsigned)interval;

  return 0;
}

static int
l_tracking_set_livetrack24_vehiclename(lua_State *L)
{
  if (lua_gettop(L) != 1)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.livetrack24.vehicle_name.SetUTF8(luaL_checkstring(L, 1));

  return 0;
}

static int
l_tracking_enable_loctome(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.loctome.enabled = true;

  return 0;
}

static int
l_tracking_disable_loctome(lua_State *L)
{
  if (lua_gettop(L) != 0)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.loctome.enabled = false;

  return 0;
}

static int
l_tracking_set_loctome_interval(lua_State *L)
{
  if (lua_gettop(L) != 1)
    return luaL_error(L, "Invalid parameters");

  const lua_Number interval = luaL_checknumber(L, 1);
  if (!std::isfinite(interval) || interval < 0 ||
      interval > std::numeric_limits<unsigned>::max())
    return luaL_argerror(L, 1,
                         "interval must be finite and within unsigned range");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  settings.loctome.interval = (unsigned)interval;

  return 0;
}

static int
l_tracking_set_loctome_vehiclename(lua_State *L)
{
  if (lua_gettop(L) != 1)
    return luaL_error(L, "Invalid parameters");

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;
  if (!settings.loctome.vehicle_name.SetUTF8(luaL_checkstring(L, 1)))
    return luaL_argerror(L, 1, "invalid UTF-8");

  return 0;
}

static constexpr struct luaL_Reg settings_funcs[] = {
  {"enable_skylines", l_tracking_enable_skylines},
  {"disable_skylines", l_tracking_disable_skylines},
  {"set_skylines_interval", l_tracking_set_skylines_interval},
  {"enable_skylines_traffic", l_tracking_enable_skylines_traffic},
  {"disable_skylines_traffic", l_tracking_disable_skylines_traffic},
  {"enable_skylines_near_traffic", l_tracking_enable_skylines_neartraffic},
  {"disable_skylines_near_traffic", l_tracking_disable_skylines_neartraffic},
  {"enable_livetrack24", l_tracking_enable_livetrack24},
  {"disable_livetrack24", l_tracking_disable_livetrack24},
  {"set_livetrack24_interval", l_tracking_set_livetrack24_interval},
  {"set_livetrack24_vehiclename", l_tracking_set_livetrack24_vehiclename},
  {"enable_loctome", l_tracking_enable_loctome},
  {"disable_loctome", l_tracking_disable_loctome},
  {"set_loctome_interval", l_tracking_set_loctome_interval},
  {"set_loctome_vehiclename", l_tracking_set_loctome_vehiclename},
  {nullptr, nullptr}
};

void
Lua::InitTracking(lua_State *L)
{
  lua_getglobal(L, "xcsoar");

  lua_newtable(L);

  MakeIndexMetaTableFor(L, RelativeStackIndex{-1}, l_tracking_index);

  luaL_setfuncs(L, settings_funcs, 0);

  lua_setfield(L, -2, "tracking");

  lua_pop(L, 1);
}
