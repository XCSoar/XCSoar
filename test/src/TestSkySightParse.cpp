// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestSkySight.hpp"
#include "Weather/SkySight/Parse.hpp"
#include "TestUtil.hpp"

#include <boost/json.hpp>

#include <array>

using namespace SkySight;

/* 2026-12-13T00:00:00Z */
static constexpr time_t DAY = 1797120000;
static constexpr time_t HOUR = 60 * 60;

template<typename F>
static bool
Throws(F &&f) noexcept
{
  try {
    f();
    return false;
  } catch (...) {
    return true;
  }
}

static void
TestLayers()
{
  const auto body = boost::json::parse(R"({"data":[
    {"id":"thermal-height","name":"Thermal height","units":"m",
     "revision":3,"timeResolution":"instant",
     "legend":{"mode":"stepped","colorStops":[
       {"rgba":[0,0,143,255],"value":300.0}]},
     "tiles":{"mediaType":"image/webp","crs":"EPSG:3857","scheme":"xyz",
              "tileSize":256,"minZoom":0,"maxZoom":7,
              "templates":{"global":"x","model":"y"}}},
    {"id":"potential-flight-distance","name":"Potential flight distance",
     "units":"km","revision":1,"timeResolution":"daily",
     "tiles":{"crs":"EPSG:3857","scheme":"xyz","minZoom":2,"maxZoom":99}},
    {"id":"../evil","name":"Unsafe",
     "tiles":{"crs":"EPSG:3857","scheme":"xyz"}},
    {"id":"other-grid","name":"Other grid",
     "tiles":{"crs":"EPSG:4326","scheme":"xyz"}},
    {"id":"tms","name":"TMS",
     "tiles":{"crs":"EPSG:3857","scheme":"tms"}},
    {"id":"no-tiles","name":"No tiles"},
    "junk",
    {"id":"nameless","tiles":{"crs":"EPSG:3857","scheme":"xyz"}}
  ]})");

  const auto layers = ParseLayers(body);
  ok1(layers.size() == 3);

  ok1(layers[0].id == "thermal-height");
  ok1(layers[0].name == "Thermal height");
  ok1(layers[0].units == "m");
  ok1(layers[0].revision == 3);
  ok1(!layers[0].daily);
  ok1(!layers[0].SupportsLiveTiles());
  /* zoom level 0 cannot be displayed */
  ok1(layers[0].zoom_min == 1);
  ok1(layers[0].zoom_max == 7);

  ok1(layers[1].id == "potential-flight-distance");
  ok1(layers[1].daily);
  ok1(layers[1].zoom_min == 2);
  ok1(layers[1].zoom_max == GeoBitmap::MAX_TILE_ZOOM);

  ok1(layers[2].id == "nameless");
  ok1(layers[2].name == "nameless");
  ok1(layers[2].revision == 0);

  ok1(ParseLayers(boost::json::parse(R"({"data":[]})")).empty());
  ok1(Throws([]{ (void)ParseLayers(boost::json::parse(R"({"data":{}})")); }));
  ok1(Throws([]{ (void)ParseLayers(boost::json::parse(R"([])")); }));
  ok1(Throws([]{
    (void)ParseLayers(boost::json::parse(R"({"layers":[]})"));
  }));
}

static void
TestFoldLevelLayers()
{
  auto layers = ParseLayers(boost::json::parse(R"({"data":[
    {"id":"thermal-height","name":"Thermal height","revision":3,
     "tiles":{"crs":"EPSG:3857","scheme":"xyz","minZoom":0,"maxZoom":7}},
    {"id":"wave-2000m","name":"Vertical velocity 2000m","units":"m/s",
     "revision":5,
     "tiles":{"crs":"EPSG:3857","scheme":"xyz","minZoom":0,"maxZoom":7}},
    {"id":"wave-1000m","name":"Vertical velocity 1000m","units":"m/s",
     "revision":4,
     "tiles":{"crs":"EPSG:3857","scheme":"xyz","minZoom":2,"maxZoom":6}},
    {"id":"wind-1000m","name":"Wind speed at 1000 m MSL","revision":1,
     "tiles":{"crs":"EPSG:3857","scheme":"xyz"}},
    {"id":"wave-7000m","name":"Vertical velocity 7000m","units":"m/s",
     "revision":6,
     "tiles":{"crs":"EPSG:3857","scheme":"xyz","minZoom":0,"maxZoom":7}},
    {"id":"wave-top","name":"Not a level",
     "tiles":{"crs":"EPSG:3857","scheme":"xyz"}},
    {"id":"wavelength-1000m","name":"Another forecast",
     "tiles":{"crs":"EPSG:3857","scheme":"xyz"}},
    {"id":"wave-500m","name":"A daily one","timeResolution":"daily",
     "tiles":{"crs":"EPSG:3857","scheme":"xyz"}}
  ]})"));
  ok1(layers.size() == 8);

  FoldLevelLayers(layers, "wave", "Wave");
  ok1(layers.size() == 6);

  /* the levels take the place of the first of them */
  ok1(layers[0].id == "thermal-height");
  ok1(!layers[0].HasLevels());
  ok1(layers[0].GetTileLayerId() == "thermal-height");
  ok1(layers[0].GetTileRevision(0) == 3);

  const auto &wave = layers[1];
  ok1(wave.id == "wave");
  ok1(wave.name == "Wave");
  ok1(wave.units == "m/s");
  ok1(!wave.daily);
  ok1(wave.HasLevels());

  /* only the zoom levels that every altitude has */
  ok1(wave.zoom_min == 2);
  ok1(wave.zoom_max == 6);

  /* lowest first, whatever the order of the catalogue */
  ok1(wave.levels.size() == 3);
  ok1(wave.levels[0].altitude == 1000);
  ok1(wave.levels[1].altitude == 2000);
  ok1(wave.levels[2].altitude == 7000);
  ok1(wave.level == 0);
  ok1(wave.level_auto);
  ok1(wave.GetTileLayerId() == "wave-1000m");
  ok1(wave.GetTileLayerId(2) == "wave-7000m");
  ok1(wave.GetTileRevision(0) == 4);
  ok1(wave.GetTileRevision(1) == 5);

  ok1(layers[2].id == "wind-1000m");
  ok1(layers[3].id == "wave-top");
  ok1(layers[4].id == "wavelength-1000m");
  ok1(layers[5].id == "wave-500m");

  /* nothing to fold */
  FoldLevelLayers(layers, "wave", "Wave");
  ok1(layers.size() == 6);
  FoldLevelLayers(layers, "ridge", "Ridge");
  ok1(layers.size() == 6);

  /* a layer of that name is in the way */
  FoldLevelLayers(layers, "wind", "Wind");
  ok1(layers[2].id == "wind" && layers[2].levels.size() == 1);
  layers.emplace_back().id = "wind-2000m";
  FoldLevelLayers(layers, "wind", "Wind");
  ok1(layers.size() == 7 && layers[6].id == "wind-2000m");
}

static void
TestAvailability()
{
  const auto first = ParseAvailability(boost::json::parse(R"({"data":{
    "date":"2026-12-13","timeZone":"UTC",
    "updatedAt":"2026-12-13T01:42:08Z",
    "frames":[
      {"validTime":"2026-12-13T03:30:00Z","updatedAt":"2026-12-13T01:35:12Z"},
      {"validTime":"2026-12-13T03:00:00Z","updatedAt":"2026-12-13T01:35:12Z"},
      {"validTime":"2026-12-13T23:30:00Z","updatedAt":null},
      {"validTime":"13 December","updatedAt":"2026-12-13T01:35:12Z"},
      {"updatedAt":"2026-12-13T01:35:12Z"},
      7
    ],
    "daily":[
      {"layerId":"potential-flight-distance","date":"2026-12-13",
       "updatedAt":"2026-12-13T01:42:08Z"},
      {"layerId":"potential-flight-distance","date":"2026-13-45",
       "updatedAt":"2026-12-13T01:42:08Z"},
      {"layerId":"bad id","date":"2026-12-13",
       "updatedAt":"2026-12-13T01:42:08Z"}
    ],
    "models":[{"id":"ecmwf","name":"ECMWF",
      "updatedAt":"2026-12-13T01:10:05Z",
      "frames":[{"validTime":"2026-12-13T09:00:00Z",
                 "updatedAt":"2026-12-13T01:10:05Z"}],
      "daily":[]}],
    "links":{"layers":"/api/v2/layers?model=global",
             "tileSession":"/api/v2/tiles/session"},
    "location":{"latitude":-33.36,"longitude":148.1}
  }})"));

  /* sorted; the frames of the single models are not used */
  ok1(first.frames.size() == 3);
  ok1(first.frames[0].time == DAY + 3 * HOUR);
  ok1(first.frames[0].updated == DAY + HOUR + 35 * 60 + 12);
  ok1(first.frames[1].time == DAY + 3 * HOUR + 30 * 60);
  ok1(first.frames[2].time == DAY + 23 * HOUR + 30 * 60);
  ok1(first.frames[2].updated == 0);

  ok1(first.daily.size() == 1);
  ok1(first.daily[0].layer_id == "potential-flight-distance");
  ok1(first.daily[0].date == DAY);
  ok1(first.daily[0].updated == DAY + HOUR + 42 * 60 + 8);

  /* the next UTC day repeats one step with a newer publication */
  const auto second = ParseAvailability(boost::json::parse(R"({"data":{
    "date":"2026-12-14","updatedAt":null,
    "frames":[
      {"validTime":"2026-12-14T00:00:00Z","updatedAt":"2026-12-13T07:00:00Z"},
      {"validTime":"2026-12-13T23:30:00Z","updatedAt":"2026-12-13T07:00:00Z"}
    ],
    "daily":[
      {"layerId":"potential-flight-distance","date":"2026-12-14",
       "updatedAt":"2026-12-13T07:00:00Z"},
      {"layerId":"another-daily","date":"2026-12-14",
       "updatedAt":"2026-12-13T07:00:00Z"}
    ]
  }})"));
  ok1(second.frames.size() == 2);
  ok1(second.daily.size() == 2);

  const std::array days{first, second};
  const auto frames = MergeFrames(days);
  ok1(frames.size() == 4);
  ok1(frames[0].time == DAY + 3 * HOUR);
  ok1(frames[2].time == DAY + 23 * HOUR + 30 * 60);
  ok1(frames[2].updated == DAY + 7 * HOUR);
  ok1(frames[3].time == DAY + 24 * HOUR);

  const auto daily = MergeDailyFrames(days, "potential-flight-distance");
  ok1(daily.size() == 2);
  ok1(daily[0].time == DAY);
  ok1(daily[1].time == DAY + 24 * HOUR);
  ok1(daily[1].updated == DAY + 7 * HOUR);
  ok1(MergeDailyFrames(days, "thermal-height").empty());

  /* nothing published yet */
  const auto empty = ParseAvailability(boost::json::parse(
    R"({"data":{"date":"2026-12-20","updatedAt":null,
        "frames":[],"daily":[],"models":[]}})"));
  ok1(empty.frames.empty());
  ok1(empty.daily.empty());

  ok1(Throws([]{
    (void)ParseAvailability(boost::json::parse(R"({"data":[]})"));
  }));
}

static void
TestTileGrant()
{
  using std::chrono::seconds;
  const std::chrono::steady_clock::time_point now{seconds{1000}};

  const auto grant = ParseTileGrant(boost::json::parse(R"({"data":{
    "serverTime":1797130800,"expiresAt":1797132600,
    "refreshAfterSeconds":900,
    "tileOrigin":"https://edge3.skysight.io",
    "authorizationQuery":"Policy=p&Signature=s&Key-Pair-Id=k",
    "satelliteStatusUrl":"https://edge3.skysight.io/satellite/status?Policy=p",
    "tileTemplates":{
      "raster":"https://edge3.skysight.io/raster/v1/global/{date}/{time}/{style}/{z}/{x}/{y}?Policy=p",
      "rasterDaily":"https://edge3.skysight.io/raster/v1/global/{date}/{style}/{z}/{x}/{y}?Policy=p",
      "satellite":"https://edge3.skysight.io/satellite/tiles/{z}/{x}/{y}?date={date}&Policy=p",
      "radar":"http://edge3.skysight.io/satellite/radar/{z}/{x}/{y}?date={date}&Policy=p"
    }}})"), now);

  ok1(grant.IsDefined());
  ok1(grant.raster.starts_with("https://edge3.skysight.io/raster/v1/"));
  ok1(grant.raster_daily.find("{time}") == std::string::npos);
  ok1(grant.satellite.find("date={date}") != std::string::npos);
  /* a template without TLS would leak the credential */
  ok1(grant.radar.empty());
  ok1(grant.satellite_status_url.ends_with("/satellite/status?Policy=p"));

  /* the lifetime is counted on the monotonic clock: the device clock
     may be wrong */
  ok1(grant.renew_at == now + seconds{900});
  ok1(grant.expires_at == now + seconds{1800});
  ok1(grant.IsUsable(now));
  ok1(!grant.ShouldRenew(now + seconds{899}));
  ok1(grant.ShouldRenew(now + seconds{900}));
  ok1(grant.IsUsable(now + seconds{1799}));
  ok1(!grant.IsUsable(now + seconds{1800}));

  /* no usable renewal hint: renew at half time */
  const auto unhinted = ParseTileGrant(boost::json::parse(R"({"data":{
    "serverTime":100,"expiresAt":700,"refreshAfterSeconds":9000,
    "tileTemplates":{"raster":"https://example.com/{z}/{x}/{y}"}}})"),
    now);
  ok1(unhinted.renew_at == now + seconds{300});
  ok1(unhinted.expires_at == now + seconds{600});

  const TileGrant none;
  ok1(!none.IsDefined());
  ok1(!none.IsUsable(now));
  ok1(none.ShouldRenew(now));

  ok1(Throws([now]{
    /* already expired */
    (void)ParseTileGrant(boost::json::parse(R"({"data":{
      "serverTime":700,"expiresAt":700,"refreshAfterSeconds":10,
      "tileTemplates":{"raster":"https://example.com/{z}/{x}/{y}"}}})"),
      now);
  }));
  ok1(Throws([now]{
    /* implausibly long */
    (void)ParseTileGrant(boost::json::parse(R"({"data":{
      "serverTime":0,"expiresAt":1797132600,"refreshAfterSeconds":10,
      "tileTemplates":{"raster":"https://example.com/{z}/{x}/{y}"}}})"),
      now);
  }));
  ok1(Throws([now]{
    (void)ParseTileGrant(boost::json::parse(R"({"data":{
      "serverTime":100,"expiresAt":700,
      "tileTemplates":{"raster":"ftp://example.com/{z}/{x}/{y}"}}})"),
      now);
  }));
  ok1(Throws([now]{
    (void)ParseTileGrant(boost::json::parse(
      R"({"data":{"serverTime":100,"expiresAt":700}})"), now);
  }));
}

static void
TestObservationStatus()
{
  const auto sources = ParseObservationStatus(boost::json::parse(R"({
    "himawari":{"available":true,
      "bounds":{"lat_max":73.0,"lat_min":-65.0,"lon_max":180.0,"lon_min":99.0},
      "forecast":[1797122400],"interval":10,
      "iso_timestamp":"2026-12-13T00:30:00+00:00",
      "timestamp":1797121800,"type":"satellite"},
    "bom":{"available":true,
      "bounds":{"lat_max":-8.0,"lat_min":-46.0,"lon_max":160.0,"lon_min":105.0},
      "interval":5,"timestamp":1797121500,"type":"radar"},
    "meteosat":{"available":true,
      "bounds":{"lat_max":70,"lat_min":-70,"lon_max":70,"lon_min":-70},
      "timestamp":1797121200,"type":"satellite"},
    "old-meteosat":{"available":true,
      "bounds":{"lat_max":70,"lat_min":-70,"lon_max":70,"lon_min":-70},
      "interval":15,"timestamp":1797120300,"type":"satellite"},
    "goes":{"available":false,
      "bounds":{"lat_max":70,"lat_min":-70,"lon_max":-20,"lon_min":-150},
      "interval":10,"timestamp":1797121800,"type":"satellite"},
    "strikes":{"available":true,
      "bounds":{"lat_max":70,"lat_min":-70,"lon_max":70,"lon_min":-70},
      "interval":1,"timestamp":1797121800,"type":"lightning"},
    "upside-down":{"available":true,
      "bounds":{"lat_max":-70,"lat_min":70,"lon_max":70,"lon_min":-70},
      "interval":10,"timestamp":1797121800,"type":"satellite"},
    "timeless":{"available":true,
      "bounds":{"lat_max":70,"lat_min":-70,"lon_max":70,"lon_min":-70},
      "interval":10,"type":"satellite"},
    "junk":17
  })"));

  ok1(sources.size() == 4);

  const GeoPoint sydney{Angle::Degrees(151.2), Angle::Degrees(-33.9)};
  const GeoPoint perth{Angle::Degrees(115.9), Angle::Degrees(-31.9)};
  const GeoPoint munich{Angle::Degrees(11.6), Angle::Degrees(48.1)};
  const GeoPoint denver{Angle::Degrees(-105.0), Angle::Degrees(39.7)};

  const auto *satellite = FindObservationSource(sources, false, sydney);
  ok1(satellite != nullptr);
  ok1(satellite != nullptr && satellite->timestamp == 1797121800);
  ok1(satellite != nullptr && satellite->interval == 600);
  ok1(satellite != nullptr && !satellite->radar);

  const auto *radar = FindObservationSource(sources, true, perth);
  ok1(radar != nullptr);
  ok1(radar != nullptr && radar->timestamp == 1797121500);
  ok1(radar != nullptr && radar->interval == 300);

  /* two sources cover Europe: the newer image wins; it does not
     state its interval */
  const auto *europe = FindObservationSource(sources, false, munich);
  ok1(europe != nullptr);
  ok1(europe != nullptr && europe->timestamp == 1797121200);
  ok1(europe != nullptr && europe->interval == 600);

  ok1(FindObservationSource(sources, true, munich) == nullptr);
  /* the source over America is not available */
  ok1(FindObservationSource(sources, false, denver) == nullptr);

  ok1(ParseObservationStatus(boost::json::parse("{}")).empty());
  ok1(Throws([]{ (void)ParseObservationStatus(boost::json::parse("[]")); }));
}

/**
 * A number that is not a whole number must not end the program: the
 * parsers run on whatever the server sends.
 */
static void
TestInexactNumbers()
{
  const auto layers = ParseLayers(boost::json::parse(R"({"data":[
    {"id":"fraction","revision":1.5,
     "tiles":{"crs":"EPSG:3857","scheme":"xyz",
              "minZoom":2.0,"maxZoom":6.9}},
    {"id":"huge","revision":18446744073709551615,
     "tiles":{"crs":"EPSG:3857","scheme":"xyz","maxZoom":1e300}}
  ]})"));
  ok1(layers.size() == 2);
  ok1(layers[0].revision == 1);
  ok1(layers[0].zoom_min == 2);
  ok1(layers[0].zoom_max == 6);
  ok1(layers[1].revision == 0);
  ok1(layers[1].zoom_min == 1);
  ok1(layers[1].zoom_max == 1);

  using std::chrono::seconds;
  const std::chrono::steady_clock::time_point now{seconds{1000}};
  const auto grant = ParseTileGrant(boost::json::parse(R"({"data":{
    "serverTime":1797130800.25,"expiresAt":1797132600.75,
    "refreshAfterSeconds":900.5,
    "satelliteStatusUrl":"https://edge3.skysight.io/status?Policy=p",
    "tileTemplates":{
      "raster":"https://edge3.skysight.io/r/{date}/{time}/{style}/{z}/{x}/{y}"
    }}})"), now);
  ok1(grant.renew_at == now + seconds{900});
  ok1(grant.expires_at == now + seconds{1800});

  /* a time before 1970 is no time */
  ok1(Throws([now]{
    (void)ParseTileGrant(boost::json::parse(R"({"data":{
      "serverTime":-9000000000000000000,"expiresAt":9000000000000000000,
      "tileTemplates":{"raster":"https://edge3.skysight.io/r/{z}"}
    }})"), now);
  }));

  const auto sources = ParseObservationStatus(boost::json::parse(R"({
    "fraction":{"available":true,
      "bounds":{"lat_max":70,"lat_min":-70,"lon_max":70,"lon_min":-70},
      "interval":7.5,"timestamp":1797121800.5,"type":"satellite"},
    "fast":{"available":true,
      "bounds":{"lat_max":70,"lat_min":-70,"lon_max":70,"lon_min":-70},
      "interval":0.1,"timestamp":1797121800,"type":"radar"}
  })"));
  ok1(sources.size() == 2);
  ok1(sources[0].timestamp == 1797121800);
  ok1(sources[0].interval + sources[1].interval == 450 + 600);
}

static void
TestAccountStatus()
{
  const auto active = ParseAccountStatus(boost::json::parse(
    R"({"data":{"status":"active","hasAccess":true,
        "expiresAt":"2026-12-14T00:00:00Z"}})"));
  ok1(active.state == AccountStatus::State::ACTIVE);
  ok1(active.has_access);
  ok1(active.expires == DAY + 24 * HOUR);

  const auto trial = ParseAccountStatus(boost::json::parse(
    R"({"data":{"status":"trial","hasAccess":true,"expiresAt":null}})"));
  ok1(trial.state == AccountStatus::State::TRIAL);
  ok1(trial.has_access);
  ok1(trial.expires == 0);

  const auto expired = ParseAccountStatus(boost::json::parse(
    R"({"data":{"status":"expired","hasAccess":false,
        "expiresAt":"2026-12-12T00:00:00Z"}})"));
  ok1(expired.state == AccountStatus::State::EXPIRED);
  ok1(!expired.has_access);

  const auto unknown = ParseAccountStatus(boost::json::parse(
    R"({"data":{"status":"paused","hasAccess":false}})"));
  ok1(unknown.state == AccountStatus::State::UNKNOWN);
  ok1(!unknown.has_access);

  ok1(Throws([]{
    (void)ParseAccountStatus(boost::json::parse(
      R"({"data":{"status":"active"}})"));
  }));
}

static void
TestProblemCode()
{
  ok1(ParseProblemCode(
        R"({"type":"https://skysight.io/problems/insufficient_scope",)"
        R"("title":"Forbidden","status":403,"code":"insufficient_scope",)"
        R"("detail":"Tile authorization failed."})") ==
      "insufficient_scope");
  ok1(ParseProblemCode(R"({"status":403})").empty());
  ok1(ParseProblemCode(R"({"code":403})").empty());
  ok1(ParseProblemCode("<Error><Code>AccessDenied</Code></Error>").empty());
  ok1(ParseProblemCode("").empty());
}

void
TestSkySightParse()
{
  TestLayers();
  TestFoldLevelLayers();
  TestAvailability();
  TestTileGrant();
  TestObservationStatus();
  TestInexactNumbers();
  TestAccountStatus();
  TestProblemCode();
}
