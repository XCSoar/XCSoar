// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Weather/NOAAStore.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Profile.hpp"
#include "TestUtil.hpp"

#include <string>

static std::string saved_stations;

void
Profile::Save() noexcept
{
}

const char *
Profile::Get(std::string_view key, const char *default_value) noexcept
{
  if (key == ProfileKeys::WeatherStations)
    return saved_stations.c_str();

  return default_value;
}

void
Profile::Set(std::string_view key, const std::string &value) noexcept
{
  if (key == ProfileKeys::WeatherStations)
    saved_stations = value;
}

static void
TestSaveLoad(unsigned n)
{
  std::string codes;
  for (unsigned i = 0; i < n; ++i) {
    codes += "AA";
    codes.push_back('A' + i / 26);
    codes.push_back('A' + i % 26);
    codes.push_back(',');
  }

  saved_stations = codes;

  NOAAStore store;
  ok1(store.LoadFromProfile());
  ok1(store.Count() == n);

  saved_stations.clear();
  store.SaveToProfile();
  ok1(saved_stations == codes);
}

int main()
{
  plan_tests(9);

  TestSaveLoad(20);
  TestSaveLoad(24);
  TestSaveLoad(100);

  return exit_status();
}
