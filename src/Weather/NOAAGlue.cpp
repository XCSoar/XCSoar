// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "NOAAGlue.hpp"
#include "NOAAStore.hpp"
#include "Profile/Profile.hpp"

#include <algorithm>
#include <string>

NOAAStore *noaa_store;

bool
NOAAStore::LoadFromString(const char *string)
{
  const char *s = string;
  while (s != NULL && *s && !full()) {
    const char *next = strchr(s, ',');
    if ((next != NULL && next - s == 4) || (next == NULL && strlen(s) == 4)) {
      char code[5];
      std::copy_n(s, 4, code);
      code[4] = '\0';
      if (IsValidCode(code))
        AddStation(code);
    }
    s = (next == NULL) ? NULL : next + 1;
  }
  return true;
}

bool
NOAAStore::LoadFromProfile()
{
  const char *stations = Profile::Get(ProfileKeys::WeatherStations);
  if (stations == NULL)
    return false;

  return LoadFromString(stations);
}

void
NOAAStore::SaveToProfile()
{
  std::string buffer;
  for (auto i = begin(), e = end(); i != e; ++i) {
    const char *code = i->code;
    buffer.append(code, strlen(code));
    buffer.push_back(',');
  }

  Profile::Set(ProfileKeys::WeatherStations, buffer);
  Profile::Save();
}
