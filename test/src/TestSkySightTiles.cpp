// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestSkySight.hpp"
#include "Weather/SkySight/Layers.hpp"
#include "Weather/SkySight/Parse.hpp"
#include "Weather/SkySight/Tiles.hpp"
#include "Geo/GeoPoint.hpp"
#include "TestUtil.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

using namespace SkySight;

/* 2026-12-13T00:00:00Z */
static constexpr time_t DAY = 1797120000;
static constexpr time_t HOUR = 60 * 60;

static TileGrant
MakeGrant()
{
  TileGrant grant;
  grant.raster =
    "https://edge3.skysight.io/raster/v1/global/{date}/{time}/{style}"
    "/{z}/{x}/{y}?Policy=p~1&Signature=s%2B&Key-Pair-Id=k";
  grant.raster_daily =
    "https://edge3.skysight.io/raster/v1/global/{date}/{style}"
    "/{z}/{x}/{y}?Policy=p~1";
  grant.satellite =
    "https://edge3.skysight.io/satellite/tiles/{z}/{x}/{y}"
    "?date={date}&Policy=p~1";
  grant.radar =
    "https://edge3.skysight.io/satellite/radar/{z}/{x}/{y}"
    "?date={date}&Policy=p~1";
  return grant;
}

static void
TestKind()
{
  Layer layer;
  layer.id = "thermal-height";
  ok1(GetTileKind(layer) == TileKind::FORECAST);

  layer.daily = true;
  ok1(GetTileKind(layer) == TileKind::DAILY);

  const Layer satellite{"satellite", "Satellite", "", true};
  ok1(GetTileKind(satellite) == TileKind::SATELLITE);

  const Layer rain{"rain", "Rain", "", true};
  ok1(GetTileKind(rain) == TileKind::RADAR);
}

static void
TestUrl()
{
  /* Keep '%' out of ok1() expressions: tap prints them with printf. */
  const auto grant = MakeGrant();
  const GeoBitmap::TileData tile{5, 29, 19};

  const std::string forecast = MakeTileUrl(
    grant, TileKind::FORECAST, "thermal-height",
    DAY + 3 * HOUR + 30 * 60, tile);
  const std::string forecast_expected =
    "https://edge3.skysight.io/raster/v1/global/20261213/0330"
    "/thermal-height/5/29/19?Policy=p~1&Signature=s%2B&Key-Pair-Id=k";
  ok1(forecast == forecast_expected);

  const std::string daily = MakeTileUrl(
    grant, TileKind::DAILY, "potential-flight-distance", DAY, tile);
  const std::string daily_expected =
    "https://edge3.skysight.io/raster/v1/global/20261213"
    "/potential-flight-distance/5/29/19?Policy=p~1";
  ok1(daily == daily_expected);

  /* the frame goes into the query, so its slashes are escaped */
  const std::string satellite = MakeTileUrl(
    grant, TileKind::SATELLITE, "satellite", DAY + 30 * 60, tile);
  const std::string satellite_expected =
    "https://edge3.skysight.io/satellite/tiles/5/29/19"
    "?date=2026%2F12%2F13%2F0030&Policy=p~1";
  ok1(satellite == satellite_expected);

  const std::string radar = MakeTileUrl(
    grant, TileKind::RADAR, "rain", DAY + 23 * HOUR + 55 * 60, tile);
  const std::string radar_expected =
    "https://edge3.skysight.io/satellite/radar/5/29/19"
    "?date=2026%2F12%2F13%2F2355&Policy=p~1";
  ok1(radar == radar_expected);

  /* a layer id is never trusted to be a clean path segment */
  const std::string escaped = MakeTileUrl(
    grant, TileKind::DAILY, "a/b c", DAY, tile);
  const std::string escaped_expected =
    "https://edge3.skysight.io/raster/v1/global/20261213"
    "/a%2Fb%20c/5/29/19?Policy=p~1";
  ok1(escaped == escaped_expected);

  TileGrant broken = grant;
  broken.raster = "https://example.com/{model}/{z}/{x}/{y}";
  ok1(MakeTileUrl(broken, TileKind::FORECAST, "x", DAY, tile).empty());
  broken.raster = "https://example.com/{z/{x}/{y}";
  ok1(MakeTileUrl(broken, TileKind::FORECAST, "x", DAY, tile).empty());
  broken.raster = "https://example.com/{z";
  ok1(MakeTileUrl(broken, TileKind::FORECAST, "x", DAY, tile).empty());

  /* this grant has no radar template */
  broken.radar.clear();
  ok1(MakeTileUrl(broken, TileKind::RADAR, "rain", DAY, tile).empty());
}

static void
TestFileName()
{
  const GeoBitmap::TileData tile{5, 29, 19};
  const time_t updated = DAY + HOUR;

  const auto forecast = MakeTileFileName(
    TileKind::FORECAST, "thermal-height", 3, DAY + 3 * HOUR + 30 * 60,
    updated, tile);
  ok1(forecast == "fc_202612130330_1797123600_3_thermal-height_5_29_19.webp");

  auto info = ParseTileFileName(forecast);
  ok1(info.has_value());
  ok1(info && info->kind == TileKind::FORECAST);
  ok1(info && info->time == DAY + 3 * HOUR + 30 * 60);
  ok1(info && info->updated == updated);
  ok1(info && info->revision == 3);
  ok1(info && info->layer_id == "thermal-height");
  ok1(info && info->tile == tile);

  /* a revised forecast or a restyled layer gets another file */
  ok1(MakeTileFileName(TileKind::FORECAST, "thermal-height", 3,
                       DAY + 3 * HOUR + 30 * 60, updated + 1, tile) !=
      forecast);
  ok1(MakeTileFileName(TileKind::FORECAST, "thermal-height", 4,
                       DAY + 3 * HOUR + 30 * 60, updated, tile) !=
      forecast);

  const auto daily = MakeTileFileName(
    TileKind::DAILY, "potential-flight-distance", 1, DAY, updated, tile);
  ok1(daily ==
      "fd_202612130000_1797123600_1_potential-flight-distance_5_29_19.webp");
  info = ParseTileFileName(daily);
  ok1(info && info->kind == TileKind::DAILY);
  ok1(info && info->time == DAY);

  const auto satellite = MakeTileFileName(
    TileKind::SATELLITE, "satellite", 0, DAY + 30 * 60, 0, tile);
  ok1(satellite == "ob_202612130030_satellite_5_29_19.img");
  info = ParseTileFileName(satellite);
  ok1(info.has_value());
  ok1(info && info->time == DAY + 30 * 60);
  ok1(info && info->updated == 0);
  ok1(info && info->layer_id == "satellite");
  ok1(info && info->tile == tile);

  /* the name of a layer may contain the separator */
  const auto wave = MakeTileFileName(
    TileKind::FORECAST, "wave_3000_m", 2, DAY, updated, tile);
  info = ParseTileFileName(wave);
  ok1(info && info->revision == 2);
  ok1(info && info->layer_id == "wave_3000_m");
  ok1(info && info->tile == tile);
  const auto rain = MakeTileFileName(
    TileKind::RADAR, "rain_2", 0, DAY, 0, tile);
  info = ParseTileFileName(rain);
  ok1(info && info->layer_id == "rain_2");
  ok1(info && info->tile == tile);

  ok1(MakeTileFileName(TileKind::RADAR, "rain", 0, DAY + 30 * 60, 0,
                       tile) == "ob_202612130030_rain_5_29_19.img");

  /* files of the old API and other strangers */
  ok1(!ParseTileFileName("satellite-5-29-19-2026-12-13-0030.jpg"));
  ok1(!ParseTileFileName("EUROPE-wstar_bsratio-2026-12-13-0300.v3.tif"));
  ok1(!ParseTileFileName("layers-v2.cache"));
  ok1(!ParseTileFileName("fc_2026121303_1_3_x_5_29_19.webp"));
  ok1(!ParseTileFileName("fc_202613130330_1_3_x_5_29_19.webp"));
  ok1(!ParseTileFileName("fc_202612130330_x_3_x_5_29_19.webp"));
  ok1(!ParseTileFileName("fc_202612130330"));
  ok1(!ParseTileFileName("fc_202612130330_1_3_x_5_29_19.img"));
  ok1(!ParseTileFileName("fc_202612130330_1_3_x_5_29.webp"));
  ok1(!ParseTileFileName("fc_202612130330_1_3_5_29_19.webp"));
  ok1(!ParseTileFileName("fc_202612130330_1_3_x_0_29_19.webp"));
  ok1(!ParseTileFileName("ob_202612130030_5_29_19.img"));
  ok1(!ParseTileFileName("ob_202612130030_rain_5_29_19.webp"));
  ok1(!ParseTileFileName(""));
}

[[nodiscard]] static unsigned
CountZoom(const std::vector<GeoBitmap::TileData> &tiles, unsigned zoom)
{
  return std::count_if(tiles.begin(), tiles.end(),
                       [zoom](const auto &tile) {
                         return tile.zoom == zoom;
                       });
}

[[nodiscard]] static bool
Contains(const std::vector<GeoBitmap::TileData> &tiles,
         const GeoBitmap::TileData &tile)
{
  return std::find(tiles.begin(), tiles.end(), tile) != tiles.end();
}

[[nodiscard]] static bool
HasDuplicates(std::vector<GeoBitmap::TileData> tiles)
{
  const auto less = [](const auto &a, const auto &b) {
    return std::tie(a.zoom, a.x, a.y) < std::tie(b.zoom, b.x, b.y);
  };
  std::sort(tiles.begin(), tiles.end(), less);
  return std::adjacent_find(tiles.begin(), tiles.end()) != tiles.end();
}

[[nodiscard]] static bool
IsImage(std::string_view file, uint64_t size) noexcept
{
  return IsTileImage(std::as_bytes(std::span{file}), size);
}

static void
TestTileImage()
{
  using std::string_view_literals::operator""sv;

  /* a WebP file says how long it is: 0x1a bytes after the first
     eight */
  constexpr auto webp = "RIFF\x1a\0\0\0WEBP"sv;
  ok1(IsImage(webp, 0x22));
  ok1(IsImage(webp, 0x30));

  /* cut short */
  ok1(!IsImage(webp, 0x21));
  ok1(!IsImage(webp.substr(0, 11), 11));
  ok1(!IsImage("RIFF\x1a\0\0\0WAVE"sv, 0x22));

  /* the length is not read as a signed number */
  ok1(!IsImage("RIFF\xff\xff\xff\xffWEBP"sv, 0x22));

  /* the live layers may come in the older formats */
  ok1(IsImage("\xff\xd8\xff\xe0\0\x10JFIF\0"sv, 2000));
  ok1(IsImage("\x89PNG\r\n\x1a\n\0\0\0\r"sv, 2000));

  /* what a server or a card may put in a tile's place */
  ok1(!IsImage("<!DOCTYPE html>"sv.substr(0, 12), 300));
  ok1(!IsImage("{\"code\":\"forbidden\"}"sv.substr(0, 12), 20));
  ok1(!IsImage("\0\0\0\0\0\0\0\0\0\0\0\0"sv, 4096));
  ok1(!IsImage({}, 0));
}

static void
TestPreloadTiles()
{
  const auto at = [](double latitude, double longitude) {
    return GeoPoint{Angle::Degrees(longitude), Angle::Degrees(latitude)};
  };

  ok1(GetPreloadTiles(GeoPoint::Invalid(), 1, 7, 500).empty());

  /* central New South Wales; the numbers are from the usual
     "slippy map" formula */
  const auto nsw = at(-33.36, 148.1);
  auto tiles = GetPreloadTiles(nsw, 1, 7, 500);
  ok1(tiles.size() == 18);
  ok1(!HasDuplicates(tiles));
  ok1(CountZoom(tiles, 7) == 9);
  ok1(CountZoom(tiles, 6) == 4);
  ok1(CountZoom(tiles, 5) == 4);
  ok1(CountZoom(tiles, 4) == 1);
  ok1(tiles.front().zoom == 7);
  ok1(Contains(tiles, {7, 115, 75}));
  ok1(Contains(tiles, {7, 117, 77}));
  ok1(!Contains(tiles, {7, 114, 75}));
  ok1(!Contains(tiles, {7, 117, 78}));
  ok1(Contains(tiles, {6, 57, 37}));
  ok1(Contains(tiles, {5, 29, 19}));
  ok1(Contains(tiles, {4, 14, 9}));

  /* only the zoom levels the layer has */
  tiles = GetPreloadTiles(nsw, 1, 5, 500);
  ok1(tiles.size() == 5);
  ok1(tiles.front().zoom == 5);

  tiles = GetPreloadTiles(nsw, 6, 12, 500);
  ok1(tiles.size() == 13);
  ok1(CountZoom(tiles, 6) == 4);

  ok1(GetPreloadTiles(nsw, 8, 12, 500).empty());

  /* a smaller square */
  tiles = GetPreloadTiles(nsw, 1, 7, 250);
  ok1(tiles.size() == 7);
  ok1(CountZoom(tiles, 7) == 4);
  ok1(Contains(tiles, {7, 116, 76}));
  ok1(Contains(tiles, {7, 117, 77}));
  ok1(!Contains(tiles, {7, 115, 75}));

  /* however small: the tile the centre is in stays, at each zoom
     level */
  tiles = GetPreloadTiles(nsw, 1, 7, 0);
  ok1(tiles.size() == 4);
  ok1(Contains(tiles, {7, 116, 76}));
  ok1(Contains(tiles, {6, 58, 38}));
  ok1(Contains(tiles, {5, 29, 19}));
  ok1(Contains(tiles, {4, 14, 9}));

  /* across the antimeridian */
  tiles = GetPreloadTiles(at(0, 179.9), 1, 7, 500);
  ok1(tiles.size() == 16);
  ok1(!HasDuplicates(tiles));
  ok1(Contains(tiles, {7, 127, 63}));
  ok1(Contains(tiles, {7, 0, 64}));
  ok1(Contains(tiles, {4, 15, 7}));
  ok1(Contains(tiles, {4, 0, 8}));

  /* a few dozen tiles wherever gliders fly */
  bool bounded = true;
  for (int latitude = -60; latitude <= 60; latitude += 5)
    for (int longitude = -180; longitude < 180; longitude += 15) {
      tiles = GetPreloadTiles(at(latitude, longitude), 1, 7, 500);
      bounded = bounded && !tiles.empty() && tiles.size() <= 42 &&
        !HasDuplicates(tiles);
    }
  ok1(bounded);

  /* and not the whole world near the pole */
  tiles = GetPreloadTiles(at(89, 0), 1, 7, 500);
  ok1(!tiles.empty() && tiles.size() <= 250);
}

static void
TestPreloadSide()
{
  /* the whole square if its tiles are not too many */
  ok1(ChoosePreloadSide([](unsigned) { return std::size_t(5000); },
                        5000) == PRELOAD_SIDE_KM);

  /* or else the widest one whose tiles are not */
  ok1(ChoosePreloadSide([](unsigned side_km) {
    return std::size_t(side_km) * 20;
  }, 5000) == 250);
  ok1(ChoosePreloadSide([](unsigned side_km) {
    return std::size_t(side_km) * 20 + 1;
  }, 5000) == 225);

  /* the tiles the centre is in are the least there is */
  ok1(ChoosePreloadSide([](unsigned) { return std::size_t(5001); },
                        5000) == 0);

  /* 20 layers and 17 forecast steps in central New South Wales: 18
     tiles for each are too many, 11 are not */
  const GeoPoint nsw{Angle::Degrees(148.1), Angle::Degrees(-33.36)};
  const auto count_tiles = [&nsw](unsigned side_km) {
    return GetPreloadTiles(nsw, 1, 7, side_km).size() * 20 * 17;
  };
  const unsigned side_km = ChoosePreloadSide(count_tiles, 5000);
  ok1(side_km == 325);
  ok1(count_tiles(side_km) == 11 * 20 * 17);
}

void
TestSkySightTiles()
{
  TestKind();
  TestUrl();
  TestFileName();
  TestTileImage();
  TestPreloadTiles();
  TestPreloadSide();
}
