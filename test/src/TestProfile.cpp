// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Profile/Profile.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Current.hpp"
#include "Profile/PageProfile.hpp"
#include "PageSettings.hpp"
#include "Profile/Map.hpp"
#include "Profile/WeatherProfile.hpp"
#include "Profile/InfoBoxConfig.hpp"
#include "Profile/TaskProfile.hpp"
#include "Tracking/Features.hpp"
#ifdef HAVE_TRACKING
#include "Profile/TrackingProfile.hpp"
#include "Tracking/TrackingSettings.hpp"
#endif
#include "Engine/Task/TaskBehaviour.hpp"
#include "InfoBoxes/InfoBoxSettings.hpp"
#include "Weather/Settings.hpp"
#include "io/FileLineReader.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "TestUtil.hpp"
#include "util/StringAPI.hxx"
#include "util/StaticString.hxx"
#include "util/PrintException.hxx"

#include <stdlib.h>

static void
TestMap()
{
  Profile::Clear();

  {
    int value;
    ok1(!Profile::Exists("key1"));
    ok1(!Profile::Get("key1", value));
    Profile::Set("key1", 4);
    ok1(Profile::Exists("key1"));
    ok1(Profile::Get("key1", value));
    ok1(value == 4);
  }

  {
    short value;
    ok1(!Profile::Get("key2", value));
    Profile::Set("key2", 123);
    ok1(Profile::Get("key2", value));
    ok1(value == 123);
  }

  {
    unsigned value;
    ok1(!Profile::Get("key3", value));
    Profile::Set("key3", -42);
    ok1(Profile::Get("key3", value));
    ok1(value == -42u);
  }

  {
    bool value;
    ok1(!Profile::Get("key4", value));
    Profile::Set("key4", true);
    ok1(Profile::Get("key4", value));
    ok1(value);
    Profile::Set("key4", false);
    ok1(Profile::Get("key4", value));
    ok1(!value);
  }

  {
    double value;
    ok1(!Profile::Get("key5", value));
    Profile::Set("key5", 1.337);
    ok1(Profile::Get("key5", value));
    ok1(equals(value, 1.337));
  }
}

static void
TestWriter()
{
  Profile::Clear();
  Profile::Set("key1", 4);
  Profile::Set("key2", "value2");

  Profile::SaveFile(Path("output/TestProfileWriter.prf"));

  FileLineReaderA reader(Path("output/TestProfileWriter.prf"));

  unsigned count = 0;
  bool found1 = false, found2 = false;

  char *line;
  while ((line = reader.ReadLine()) != NULL) {
    if (StringIsEqual(line, "key1=\"4\""))
      found1 = true;
    if (StringIsEqual(line, "key2=\"value2\""))
      found2 = true;

    count++;
  }

  ok1(count == 2);
  ok1(found1);
  ok1(found2);
}

static void
TestReader()
{
  Profile::Clear();
  Profile::LoadFile(Path("test/data/TestProfileReader.prf"));

  {
    int value;
    ok1(Profile::Exists("key1"));
    ok1(Profile::Get("key1", value));
    ok1(value == 1);
  }

  {
    StaticString<32> value;
    ok1(Profile::Exists("key2"));
    ok1(Profile::Get("key2", value));
    ok1(value == "value");
  }

  {
    int value;
    ok1(Profile::Exists("key3"));
    ok1(Profile::Get("key3", value));
    ok1(value == 5);
  }
}

static void
TestMigration()
{
  Profile::Clear();
  Profile::LoadFile(Path("test/data/TestProfileMigration.prf"));

  /* verify old keys are not present (they are consumed by migration) */
  ok1(!Profile::Exists("WPFile"));
  ok1(!Profile::Exists("AdditionalWPFile"));
  ok1(!Profile::Exists("AirspaceFile"));
  ok1(!Profile::Exists("AdditionalAirspaceFile"));
  ok1(!Profile::Exists("WatchedWPFile"));

  /* verify migrated waypoint list has primary file first */
  {
    StaticString<256> value;
    ok1(Profile::Get(ProfileKeys::WaypointFileList, value));
    ok1(value == "/path/to/main_waypoints.cup|/path/to/extra_waypoints.cup");
  }

  /* verify migrated airspace list has primary file first */
  {
    StaticString<256> value;
    ok1(Profile::Get(ProfileKeys::AirspaceFileList, value));
    ok1(value == "/path/to/main_airspace.txt|/path/to/extra_airspace.txt");
  }

  /* verify migrated watched waypoint list */
  {
    StaticString<256> value;
    ok1(Profile::Get(ProfileKeys::WatchedWaypointFileList, value));
    ok1(value == "/path/to/watched.cup");
  }

  /* verify non-migrated keys are preserved */
  {
    int value;
    ok1(Profile::Get(ProfileKeys::HomeWaypoint, value));
    ok1(value == 500);
  }
}

static void
TestWeatherPageCursorRoundTrip()
{
  PageSettings settings;
  settings.SetDefaults();

  auto &edl = settings.pages[0];
  edl.overlay = PageLayout::Overlay::EDL;
  edl.edl_time = 500000;
  edl.edl_isobar = 70000;
  edl.Normalise();

  auto &xctherm = settings.pages[1];
  xctherm.overlay = PageLayout::Overlay::XCTHERM;
  xctherm.xctherm_layer = 3;
  xctherm.xctherm_time = 15;
  xctherm.Normalise();

  settings.n_pages = 5;
  auto &skysight = settings.pages[2];
  skysight = PageLayout::Default();
  skysight.overlay = PageLayout::Overlay::SKYSIGHT;
  skysight.skysight_overlay = "wind_925";
  skysight.skysight_time = 1785542400;
  skysight.Normalise();

  auto &radar = settings.pages[3];
  radar = PageLayout::Default();
  radar.overlay = PageLayout::Overlay::EUMET;
  radar.eumet_layer = 2;
  radar.bottom = PageLayout::Bottom::WEATHER_CONTROLS;
  radar.Normalise();

  auto &satellite = settings.pages[4];
  satellite = PageLayout::Default();
  satellite.overlay = PageLayout::Overlay::EUMET;
  satellite.eumet_layer = PageLayout::RADAR_PRODUCT_COUNT + 4;
  satellite.bottom = PageLayout::Bottom::WEATHER_CONTROLS;
  satellite.Normalise();

  Profile::Clear();
  Profile::Save(Profile::map, settings);

  PageSettings loaded;
  loaded.SetDefaults();
  Profile::Load(Profile::map, loaded);

  ok1(loaded.pages[0].edl_time == edl.edl_time);
  ok1(loaded.pages[0].edl_isobar == edl.edl_isobar);
  ok1(loaded.pages[1].xctherm_layer == xctherm.xctherm_layer);
  ok1(loaded.pages[1].xctherm_time == xctherm.xctherm_time);
  ok1(loaded.pages[2].skysight_overlay == skysight.skysight_overlay);
  ok1(loaded.pages[2].skysight_time == skysight.skysight_time);
  ok1(loaded.pages[3].overlay == PageLayout::Overlay::EUMET);
  ok1(loaded.pages[3].eumet_layer == radar.eumet_layer);
  ok1(loaded.pages[4].overlay == PageLayout::Overlay::EUMET);
  ok1(loaded.pages[4].eumet_layer == satellite.eumet_layer);
  ok1(loaded.pages[3].bottom == PageLayout::Bottom::WEATHER_CONTROLS);
  ok1(loaded.pages[4].bottom == PageLayout::Bottom::WEATHER_CONTROLS);

  PageLayout clamped = PageLayout::Default();
  clamped.overlay = PageLayout::Overlay::EUMET;
  clamped.eumet_layer = PageLayout::EUMET_LAYER_COUNT;
  clamped.Normalise();
  ok1(clamped.eumet_layer == PageLayout::EUMET_LAYER_DEFAULT);

  clamped.eumet_layer = -1;
  clamped.Normalise();
  ok1(clamped.eumet_layer == PageLayout::EUMET_LAYER_DEFAULT);
}

static void
TestLegacyEumetPageMigration()
{
  Profile::Clear();

  PageSettings legacy;
  legacy.SetDefaults();
  legacy.n_pages = 2;
  legacy.pages[0].bottom = PageLayout::Bottom::WEATHER_CONTROLS;
  legacy.pages[1].bottom = PageLayout::Bottom::WEATHER_CONTROLS;
  Profile::Save(Profile::map, legacy);

  /* Radar used overlay value 5, satellite value 6, with separate keys. */
  Profile::map.Set("Page0Overlay", 5);
  Profile::map.Set("Page0RadarProduct", 2);
  Profile::map.Remove("Page0EumetLayer");
  Profile::map.Set("Page1Overlay", 6);
  Profile::map.Set("Page1SatelliteLayer", 4);
  Profile::map.Remove("Page1EumetLayer");

  PageSettings loaded;
  loaded.SetDefaults();
  Profile::Load(Profile::map, loaded);

  ok1(loaded.pages[0].overlay == PageLayout::Overlay::EUMET);
  ok1(loaded.pages[0].eumet_layer == 2);
  ok1(loaded.pages[1].overlay == PageLayout::Overlay::EUMET);
  ok1(loaded.pages[1].eumet_layer == PageLayout::RADAR_PRODUCT_COUNT + 4);

  Profile::Save(Profile::map, loaded);
  ok1(Profile::map.Exists("Page0EumetLayer"));
  ok1(!Profile::map.Exists("Page0RadarProduct"));
  ok1(Profile::map.Exists("Page1EumetLayer"));
  ok1(!Profile::map.Exists("Page1SatelliteLayer"));

  PageSettings reloaded;
  reloaded.SetDefaults();
  Profile::Load(Profile::map, reloaded);
  ok1(reloaded.pages[0].eumet_layer == 2);
  ok1(reloaded.pages[1].eumet_layer ==
      PageLayout::RADAR_PRODUCT_COUNT + 4);
}

static constexpr Path kLifecyclePath{"output/TestProfileLifecycle.prf"};
static constexpr Path kMissingPath{"output/TestProfileLifecycleMissing.prf"};

static bool
FileContains(Path path, const char *needle) noexcept
{
  char buffer[4096];
  if (!File::ReadString(path, buffer, sizeof(buffer)))
    return false;
  return StringFind(buffer, needle) != nullptr;
}

static void
WriteSampleProfile(Path path)
{
  Profile::Clear();
  Profile::Set("keep", "me");
  Profile::SaveFile(path);
}

/**
 * -profile= then Save() before Load() must not wipe the file (#3190).
 */
static void
TestSaveBeforeLoad()
{
  WriteSampleProfile(kLifecyclePath);
  Profile::Clear();
  Profile::SetFiles(kLifecyclePath);

  ok1(!Profile::IsModified());

  /* even a dirty map that never came from the file must not replace
     it */
  Profile::Set("wipe", "yes");
  ok1(Profile::IsModified());
  Profile::Save();

  ok1(File::Exists(kLifecyclePath));
  ok1(FileContains(kLifecyclePath, "keep=\"me\""));
  ok1(!FileContains(kLifecyclePath, "wipe"));
}

static void
TestLoadThenSave()
{
  WriteSampleProfile(kLifecyclePath);
  Profile::Clear();
  Profile::SetFiles(kLifecyclePath);
  Profile::Load();

  ok1(!Profile::IsModified());
  ok1(Profile::Exists("keep"));

  Profile::Set("extra", "1");
  ok1(Profile::IsModified());
  Profile::Save();

  Profile::Clear();
  Profile::LoadFile(kLifecyclePath);
  ok1(Profile::Exists("keep"));
  ok1(Profile::Exists("extra"));
}

/**
 * A missing file still counts as loaded (first run).  Save() before
 * Load() must not create it; Save() after Load() and a real change
 * may.
 */
static void
TestFailedLoadThenSave()
{
  File::Delete(kMissingPath);
  Profile::Clear();
  Profile::SetFiles(kMissingPath);

  Profile::Save();
  ok1(!File::Exists(kMissingPath));

  Profile::Load();
  Profile::Save();
  ok1(!File::Exists(kMissingPath));

  Profile::Set("new", "1");
  Profile::Save();
  ok1(File::Exists(kMissingPath));

  Profile::Clear();
  Profile::LoadFile(kMissingPath);
  ok1(Profile::Exists("new"));

  File::Delete(kMissingPath);
  File::Delete(kLifecyclePath);
}

#ifdef HAVE_HTTP

static void
TestSkySightProfileCompatibility()
{
  {
    ProfileMap map;
    WeatherSettings settings;
    settings.SetDefaults();
    ok1(settings.skysight.auto_update);

    map.Set(ProfileKeys::SkySightAutoUpdate, false);
    Profile::Load(map, settings);
    ok1(!settings.skysight.auto_update);
  }

  {
    ProfileMap map;
    map.Set(ProfileKeys::LegacySkySightEmail, "legacy@example.com");
    map.Set(ProfileKeys::LegacySkySightPassword, "legacy-password");
    map.Set(ProfileKeys::LegacySkySightRegion, "EUROPE");

    WeatherSettings settings{};
    Profile::Load(map, settings);
    ok1(settings.skysight.email == "legacy@example.com");
    ok1(settings.skysight.password == "legacy-password");
    ok1(settings.skysight.region == "EUROPE");
  }

  {
    ProfileMap map;
    map.Set(ProfileKeys::LegacySkySightEmail, "legacy@example.com");
    map.Set(ProfileKeys::LegacySkySightPassword, "legacy-password");
    map.Set(ProfileKeys::LegacySkySightRegion, "EUROPE");
    map.Set(ProfileKeys::SkySightEmail, "canonical@example.com");
    map.Set(ProfileKeys::SkySightPassword, "canonical-password");
    map.Set(ProfileKeys::SkySightRegion, "NZ");

    WeatherSettings settings{};
    Profile::Load(map, settings);
    ok1(settings.skysight.email == "canonical@example.com");
    ok1(settings.skysight.password == "canonical-password");
    ok1(settings.skysight.region == "NZ");
  }
}

#endif

static void
TestInfoBoxCustomText()
{
  /* a quotation mark or a line break cannot be stored; other
     characters, including '|', can */
  {
    InfoBoxCustomText text{};

    ok1(InfoBoxCustomText::AssignLine(text.title, "a|b\"c\n"));
    ok1(text.title == "a|bc");

    /* the same text again is not a modification */
    ok1(!InfoBoxCustomText::AssignLine(text.title, "a|bc"));

    /* a null string clears the line, like an empty one */
    ok1(InfoBoxCustomText::AssignLine(text.title, nullptr));
    ok1(text.title.empty());
  }

  /* each line is its own profile value */
  {
    ProfileMap map;

    InfoBoxSettings::Panel panel;
    panel.Clear();
    panel.contents[0] = InfoBoxFactory::e_CustomText;
    panel.text[0].title = "Page";
    panel.text[0].value = "Cruise";
    panel.text[0].comment = "one more thing";

    Profile::Save(map, panel, 7);

    ok1(map.Get("InfoBoxPanel7Title0") != nullptr &&
        StringIsEqual(map.Get("InfoBoxPanel7Title0"), "Page"));
    ok1(map.Get("InfoBoxPanel7Value0") != nullptr &&
        StringIsEqual(map.Get("InfoBoxPanel7Value0"), "Cruise"));
    ok1(map.Get("InfoBoxPanel7Comment0") != nullptr &&
        StringIsEqual(map.Get("InfoBoxPanel7Comment0"), "one more thing"));

    /* a slot without text does not add a value */
    ok1(map.Get("InfoBoxPanel7Title1") == nullptr);

    InfoBoxSettings settings;
    settings.SetDefaults();
    Profile::Load(map, settings);

    ok1(settings.panels[7].text[0].title == "Page");
    ok1(settings.panels[7].text[0].value == "Cruise");
    ok1(settings.panels[7].text[0].comment == "one more thing");
  }

  /* a missing line stays empty */
  {
    ProfileMap map;
    map.Set("InfoBoxPanel7Title0", "only a title");

    InfoBoxSettings settings;
    settings.SetDefaults();
    Profile::Load(map, settings);

    ok1(settings.panels[7].text[0].title == "only a title");
    ok1(settings.panels[7].text[0].value.empty());
    ok1(settings.panels[7].text[0].comment.empty());
  }
}

static void
TestMacCreadyLimits()
{
  TaskBehaviour settings{};

  ProfileMap map;
  map.Set(ProfileKeys::TaskMacCready, 80u);
  map.Set(ProfileKeys::SafetyMacCready, 150u);
  Profile::Load(map, settings);
  ok1(equals(settings.task_mc, TaskBehaviour::TASK_MC_MAX));
  ok1(equals(settings.safety_mc, TaskBehaviour::SAFETY_MC_MAX));

  map.Set(ProfileKeys::TaskMacCready, 5u);
  map.Set(ProfileKeys::SafetyMacCready, 32u);
  Profile::Load(map, settings);
  ok1(equals(settings.task_mc, 0.5));
  ok1(equals(settings.safety_mc, 3.2));
}


#ifdef HAVE_TRACKING
static void
TestTrackingProfile()
{
  ProfileMap map;
  TrackingSettings settings;
  settings.SetDefaults();

  /* Load LiveTrack24 settings from the profile. */
  map.Set(ProfileKeys::LiveTrack24Enabled, true);
  map.Set(ProfileKeys::LiveTrack24Username, "lt24-user");
  map.Set(ProfileKeys::LiveTrack24Password, "lt24-password");
  map.Set(ProfileKeys::LiveTrack24TrackingInterval, 45u);
  map.Set(ProfileKeys::LiveTrack24TrackingVehicleType,
          unsigned(LiveTracking::Settings::VehicleType::PARAGLIDER));
  map.Set(ProfileKeys::LiveTrack24TrackingVehicleName, "LT24 glider");
  map.Set(ProfileKeys::LiveTrack24Privacy,
          unsigned(LiveTracking::Settings::Privacy::PRIVATE));
  map.Set(ProfileKeys::LiveTrack24AskStatus, false);
  map.Set(ProfileKeys::LiveTrack24DeviceID, "lt24-device-id");

  /* Load Loctome settings from the profile. */
  map.Set(ProfileKeys::LoctomeEnabled, true);
  map.Set(ProfileKeys::LoctomeUsername, "loctome-user");
  map.Set(ProfileKeys::LoctomePassword, "loctome-password");
  map.Set(ProfileKeys::LoctomeTrackingInterval, 75u);
  map.Set(ProfileKeys::LoctomeTrackingVehicleType,
          unsigned(Loctome::Settings::VehicleType::PARAGLIDER));
  map.Set(ProfileKeys::LoctomeTrackingVehicleName, "Loctome glider");
  map.Set(ProfileKeys::LoctomePrivacy,
          unsigned(Loctome::Settings::Privacy::PRIVATE));
  map.Set(ProfileKeys::LoctomeAskStatus, false);
  map.Set(ProfileKeys::LoctomeDeviceID, "loctome-device-id");

  /* Load PureTrack settings from the profile. */
  map.Set(ProfileKeys::PureTrackEnabled, true);
  map.Set(ProfileKeys::PureTrackInsertEndpoint, "https://example.com/insert");
  map.Set(ProfileKeys::PureTrackInsertInterval, 30u);
  map.Set(ProfileKeys::PureTrackInsertDeviceID, "pt-device-id");
  map.Set(ProfileKeys::PureTrackInsertLabel, "PT glider");
  map.Set(ProfileKeys::PureTrackInsertRego, "ZK-ABC");
  map.Set(ProfileKeys::PureTrackInsertVehicleType,
          unsigned(PureTrack::Settings::VehicleType::PARAGLIDER));

  Profile::Load(map, settings);

  ok1(settings.livetrack24.enabled);
  ok1(settings.livetrack24.username == "lt24-user");
  ok1(settings.livetrack24.password == "lt24-password");
  ok1(settings.livetrack24.interval == 45);
  ok1(settings.livetrack24.vehicleType ==
      LiveTracking::Settings::VehicleType::PARAGLIDER);
  ok1(settings.livetrack24.vehicle_name == "LT24 glider");
  ok1(settings.livetrack24.privacy == LiveTracking::Settings::Privacy::PRIVATE);
  ok1(!settings.livetrack24.ask_status);
  ok1(settings.livetrack24.device_id == "lt24-device-id");

  ok1(settings.loctome.enabled);
  ok1(settings.loctome.username == "loctome-user");
  ok1(settings.loctome.password == "loctome-password");
  ok1(settings.loctome.interval == 75);
  ok1(settings.loctome.vehicleType ==
      Loctome::Settings::VehicleType::PARAGLIDER);
  ok1(settings.loctome.vehicle_name == "Loctome glider");
  ok1(settings.loctome.privacy == Loctome::Settings::Privacy::PRIVATE);
  ok1(!settings.loctome.ask_status);
  ok1(settings.loctome.device_id == "loctome-device-id");

  ok1(settings.puretrack.enabled);
  ok1(settings.puretrack.endpoint == "https://example.com/insert");
  ok1(settings.puretrack.interval == 30);
  ok1(settings.puretrack.device_id == "pt-device-id");
  ok1(settings.puretrack.label == "PT glider");
  ok1(settings.puretrack.rego == "ZK-ABC");
  ok1(settings.puretrack.vehicle_type ==
      PureTrack::Settings::VehicleType::PARAGLIDER);

  /* Missing keys must leave the service defaults intact. */
  ProfileMap empty_map;
  TrackingSettings defaults;
  defaults.SetDefaults();
  Profile::Load(empty_map, defaults);

  ok1(!defaults.livetrack24.enabled);
  ok1(defaults.livetrack24.interval == 60);
  ok1(defaults.livetrack24.vehicleType ==
      LiveTracking::Settings::VehicleType::GLIDER);
  ok1(defaults.livetrack24.privacy == LiveTracking::Settings::Privacy::PUBLIC);
  ok1(defaults.livetrack24.ask_status);
  ok1(defaults.livetrack24.username.empty());
  ok1(defaults.livetrack24.password.empty());
  ok1(defaults.livetrack24.vehicle_name.empty());
  ok1(defaults.livetrack24.device_id.empty());

  ok1(!defaults.puretrack.enabled);
  ok1(defaults.puretrack.interval == PureTrack::Settings::DEFAULT_INTERVAL);
  ok1(defaults.puretrack.vehicle_type ==
      PureTrack::Settings::VehicleType::GLIDER);
  ok1(defaults.puretrack.endpoint == PureTrack::Settings::DEFAULT_ENDPOINT);
  ok1(defaults.puretrack.device_id.empty());
  ok1(defaults.puretrack.label.empty());
  ok1(defaults.puretrack.rego.empty());

  /* The initializer creates an ID once and preserves it thereafter. */
  ProfileMap ids;
  Profile::InitLiveTrack24DeviceID(ids);

  StaticString<20> live_track24_id;
  ok1(ids.Get(ProfileKeys::LiveTrack24DeviceID, live_track24_id) &&
      !live_track24_id.empty());

  Profile::InitLiveTrack24DeviceID(ids);

  StaticString<20> live_track24_id_again;
  ok1(ids.Get(ProfileKeys::LiveTrack24DeviceID, live_track24_id_again) &&
      live_track24_id_again == live_track24_id);

  /* The Loctome initializer creates an ID once and preserves it. */
  ProfileMap loctome_ids;
  Profile::InitLoctomeDeviceID(loctome_ids);

  StaticString<20> loctome_id;
  ok1(loctome_ids.Get(ProfileKeys::LoctomeDeviceID, loctome_id) &&
      !loctome_id.empty());

  Profile::InitLoctomeDeviceID(loctome_ids);

  StaticString<20> loctome_id_again;
  ok1(loctome_ids.Get(ProfileKeys::LoctomeDeviceID, loctome_id_again) &&
      loctome_id_again == loctome_id);

  /* The PureTrack initializer creates an ID once and preserves it. */
  ProfileMap puretrack_ids;
  Profile::InitPureTrackDeviceID(puretrack_ids);

  StaticString<20> puretrack_id;
  ok1(puretrack_ids.Get(ProfileKeys::PureTrackInsertDeviceID, puretrack_id) &&
      !puretrack_id.empty());

  Profile::InitPureTrackDeviceID(puretrack_ids);

  StaticString<20> puretrack_id_again;
  ok1(puretrack_ids.Get(ProfileKeys::PureTrackInsertDeviceID,
                        puretrack_id_again) &&
      puretrack_id_again == puretrack_id);

  /* An empty Device ID must be regenerated on the next start. */
  puretrack_ids.Set(ProfileKeys::PureTrackInsertDeviceID, "");
  Profile::InitPureTrackDeviceID(puretrack_ids);

  StaticString<20> puretrack_id_regenerated;
  ok1(puretrack_ids.Get(ProfileKeys::PureTrackInsertDeviceID,
                        puretrack_id_regenerated) &&
      !puretrack_id_regenerated.empty() &&
      puretrack_id_regenerated != puretrack_id);

  /* Invalid Loctome enum values must fall back to their defaults. */
  ProfileMap invalid_enums;
  invalid_enums.Set(ProfileKeys::LoctomeTrackingVehicleType, 6);
  invalid_enums.Set(ProfileKeys::LoctomePrivacy, 3);

  TrackingSettings invalid_settings;
  invalid_settings.SetDefaults();
  invalid_settings.loctome.vehicleType =
    Loctome::Settings::VehicleType::PARAGLIDER;
  invalid_settings.loctome.privacy =
    Loctome::Settings::Privacy::PRIVATE;

  Profile::Load(invalid_enums, invalid_settings);

  ok1(invalid_settings.loctome.vehicleType ==
      Loctome::Settings::VehicleType::GLIDER);
  ok1(invalid_settings.loctome.privacy ==
      Loctome::Settings::Privacy::PUBLIC);

  invalid_enums.Set(ProfileKeys::LoctomeTrackingVehicleType, -1);
  invalid_enums.Set(ProfileKeys::LoctomePrivacy, -1);

  invalid_settings.loctome.vehicleType =
    Loctome::Settings::VehicleType::PARAGLIDER;
  invalid_settings.loctome.privacy =
    Loctome::Settings::Privacy::PRIVATE;

  Profile::Load(invalid_enums, invalid_settings);

  ok1(invalid_settings.loctome.vehicleType ==
      Loctome::Settings::VehicleType::GLIDER);
  ok1(invalid_settings.loctome.privacy ==
      Loctome::Settings::Privacy::PUBLIC);

  /* Invalid PureTrack enum values must fall back to their defaults. */
  ProfileMap invalid_pt;
  invalid_pt.Set(ProfileKeys::PureTrackInsertInterval, 0u);

  const int invalid_vehicle_types[] = {
    int(PureTrack::Settings::VehicleType::COUNT), 257, -255,
  };
  for (int vehicle_type : invalid_vehicle_types) {
    invalid_pt.Set(ProfileKeys::PureTrackInsertVehicleType, vehicle_type);
    invalid_settings.puretrack.vehicle_type =
      PureTrack::Settings::VehicleType::PARAGLIDER;

    Profile::Load(invalid_pt, invalid_settings);

    ok1(invalid_settings.puretrack.vehicle_type ==
        PureTrack::Settings::VehicleType::GLIDER);
  }
  ok1(invalid_settings.puretrack.interval ==
      PureTrack::Settings::DEFAULT_INTERVAL);
}
#endif

int main()
try {
  plan_tests(54
             + 5 + 5 + 4
             + 19
             + 10
             + 4
#ifdef HAVE_HTTP
             + 8
#endif
#ifdef HAVE_TRACKING
             + 56
#endif
             );

  TestMap();
  TestWriter();
  TestReader();
  TestMigration();
  TestWeatherPageCursorRoundTrip();
  TestLegacyEumetPageMigration();
  TestInfoBoxCustomText();
  TestMacCreadyLimits();
  TestSaveBeforeLoad();
  TestLoadThenSave();
  TestFailedLoadThenSave();
#ifdef HAVE_HTTP
  TestSkySightProfileCompatibility();
#endif
#ifdef HAVE_TRACKING
  TestTrackingProfile();
#endif

  return exit_status();
} catch (...) {
  PrintException(std::current_exception());
  return EXIT_FAILURE;
}
