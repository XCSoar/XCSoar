// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Parse.hpp"
#include "SkySightLimits.hpp"
#include "Formatter/TimeFormatter.hpp"
#include "time/BrokenDateTime.hpp"

#include <boost/json.hpp>

#include <algorithm>
#include <charconv>
#include <limits>
#include <optional>
#include <stdexcept>

using std::string_view_literals::operator""sv;

namespace SkySight {
namespace {

/** A grant lives 30 minutes at most; refuse anything implausible. */
constexpr int64_t MAX_GRANT_SECONDS = 60 * 60;

/** Satellite images arrive every ten minutes unless stated. */
constexpr unsigned DEFAULT_OBSERVATION_INTERVAL = 10 * 60;

[[noreturn]] void
Malformed()
{
  throw std::runtime_error("Malformed SkySight response");
}

const boost::json::object &
Object(const boost::json::value &value)
{
  if (!value.is_object())
    Malformed();
  return value.as_object();
}

/** JSON responses wrap their payload in a "data" member. */
const boost::json::value &
Data(const boost::json::value &body)
{
  const auto *data = Object(body).if_contains("data");
  if (data == nullptr)
    Malformed();
  return *data;
}

const boost::json::array *
Array(const boost::json::object &object, std::string_view key) noexcept
{
  const auto *value = object.if_contains(key);
  return value != nullptr ? value->if_array() : nullptr;
}

std::string_view
String(const boost::json::object &object, std::string_view key) noexcept
{
  const auto *value = object.if_contains(key);
  if (value == nullptr || !value->is_string())
    return {};
  return value->as_string();
}

/**
 * A whole number.  A fraction is cut off; #fallback if the member is
 * absent, not a number or too large.
 */
int64_t
Integer(const boost::json::object &object, std::string_view key,
        int64_t fallback) noexcept
{
  const auto *value = object.if_contains(key);
  if (value == nullptr)
    return fallback;

  if (const auto *i = value->if_int64())
    return *i;

  if (const auto *u = value->if_uint64())
    return *u <= uint64_t(std::numeric_limits<int64_t>::max())
      ? int64_t(*u)
      : fallback;

  /* not to_number<int64_t>(): it throws for a number with a
     fraction */
  constexpr double LIMIT = 9e18;
  if (const auto *d = value->if_double();
      d != nullptr && *d > -LIMIT && *d < LIMIT)
    return int64_t(*d);

  return fallback;
}

bool
Number(const boost::json::object &object, std::string_view key,
       double &out) noexcept
{
  const auto *value = object.if_contains(key);
  if (value == nullptr || !value->is_number())
    return false;
  out = value->to_number<double>();
  return true;
}

/** An ISO 8601 UTC member, or 0 if it is null, absent or invalid. */
time_t
Time(const boost::json::object &object, std::string_view key) noexcept
{
  const auto text = String(object, key);
  if (text.empty())
    return 0;

  try {
    return std::chrono::system_clock::to_time_t(ParseISO8601Utc(text));
  } catch (...) {
    return 0;
  }
}

bool
ParseNumber(std::string_view text, unsigned &value) noexcept
{
  const auto *const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  return result.ec == std::errc{} && result.ptr == end;
}

/** 00:00 UTC of a "YYYY-MM-DD" date, or 0 if it is invalid. */
time_t
Date(std::string_view text) noexcept
{
  unsigned year, month, day;
  if (text.size() != 10 || text[4] != '-' || text[7] != '-' ||
      !ParseNumber(text.substr(0, 4), year) ||
      !ParseNumber(text.substr(5, 2), month) ||
      !ParseNumber(text.substr(8, 2), day))
    return 0;

  const BrokenDateTime date{year, month, day, 0, 0};
  if (!date.IsPlausible())
    return 0;

  return std::chrono::system_clock::to_time_t(date.ToTimePoint());
}

/**
 * A signed URL from the tile grant.  It carries a credential, so
 * anything but HTTPS is refused.
 */
std::string
SecureUrl(const boost::json::object &object, std::string_view key)
{
  const auto url = String(object, key);
  return url.starts_with("https://"sv) ? std::string{url} : std::string{};
}

void
SortFrames(std::vector<ForecastFrame> &frames) noexcept
{
  /* the latest publication first among equal times, so that
     std::unique keeps it */
  std::sort(frames.begin(), frames.end(),
            [](const auto &a, const auto &b) noexcept {
              return a.time != b.time
                ? a.time < b.time
                : a.updated > b.updated;
            });
  frames.erase(std::unique(frames.begin(), frames.end(),
                           [](const auto &a, const auto &b) noexcept {
                             return a.time == b.time;
                           }),
               frames.end());
}

} // namespace

std::vector<Layer>
ParseLayers(const boost::json::value &body)
{
  const auto &data = Data(body);
  if (!data.is_array())
    Malformed();

  std::vector<Layer> layers;
  for (const auto &value : data.as_array()) {
    if (!value.is_object())
      continue;

    const auto &entry = value.as_object();
    const auto id = String(entry, "id");
    if (!IsSafeId(id))
      continue;

    const auto *tiles_value = entry.if_contains("tiles");
    if (tiles_value == nullptr || !tiles_value->is_object())
      continue;

    const auto &tiles = tiles_value->as_object();
    if (String(tiles, "scheme") != "xyz"sv ||
        String(tiles, "crs") != "EPSG:3857"sv)
      continue;

    /* GeoBitmap::TileData cannot express zoom level 0 */
    const auto zoom_min = std::clamp<int64_t>(
      Integer(tiles, "minZoom", 1), 1, GeoBitmap::MAX_TILE_ZOOM);
    const auto zoom_max = std::clamp<int64_t>(
      Integer(tiles, "maxZoom", zoom_min), zoom_min,
      GeoBitmap::MAX_TILE_ZOOM);

    const auto name = String(entry, "name");
    Layer layer{
      std::string{id}, std::string{name.empty() ? id : name}, {},
      true, false, true,
      unsigned(zoom_min), unsigned(zoom_max),
    };
    layer.units = String(entry, "units");
    layer.revision = unsigned(std::max<int64_t>(
      Integer(entry, "revision", 0), 0));
    layer.daily = String(entry, "timeResolution") == "daily"sv;
    layers.push_back(std::move(layer));
  }

  return layers;
}

/**
 * The altitude [m] in the id of one level of the forecast @p prefix:
 * 3000 in "wave-3000m".
 */
[[nodiscard]] static std::optional<unsigned>
ParseLevelAltitude(std::string_view id, std::string_view prefix) noexcept
{
  if (!id.starts_with(prefix))
    return std::nullopt;

  id.remove_prefix(prefix.size());
  if (id.size() < 3 || id.front() != '-' || id.back() != 'm')
    return std::nullopt;

  id.remove_prefix(1);
  id.remove_suffix(1);

  unsigned altitude;
  const auto *const end = id.data() + id.size();
  const auto [last, error] = std::from_chars(id.data(), end, altitude);
  if (error != std::errc{} || last != end)
    return std::nullopt;

  return altitude;
}

void
FoldLevelLayers(std::vector<Layer> &layers, std::string_view prefix,
                std::string_view name)
{
  if (std::any_of(layers.begin(), layers.end(),
                  [prefix](const Layer &layer) noexcept {
                    return layer.id == prefix;
                  }))
    /* the new layer could not be told from this one */
    return;

  Layer folded;
  std::size_t position = 0;

  for (std::size_t i = 0; i < layers.size();) {
    auto &layer = layers[i];
    const auto altitude = ParseLevelAltitude(layer.id, prefix);
    if (!altitude || layer.daily || layer.SupportsLiveTiles()) {
      ++i;
      continue;
    }

    if (folded.levels.empty()) {
      position = i;
      folded = layer;
      folded.id = prefix;
      folded.name = name;
      folded.revision = 0;
    } else {
      /* the zoom levels that all of them have */
      folded.zoom_min = std::max(folded.zoom_min, layer.zoom_min);
      folded.zoom_max = std::max(std::min(folded.zoom_max, layer.zoom_max),
                                 folded.zoom_min);
    }

    folded.levels.push_back({*altitude, std::move(layer.id),
                             layer.revision});
    layers.erase(layers.begin() + i);
  }

  if (folded.levels.empty())
    return;

  std::sort(folded.levels.begin(), folded.levels.end(),
            [](const LayerLevel &a, const LayerLevel &b) noexcept {
              return a.altitude < b.altitude;
            });

  layers.insert(layers.begin() + position, std::move(folded));
}

ForecastAvailability
ParseAvailability(const boost::json::value &body)
{
  const auto &data = Object(Data(body));

  ForecastAvailability result;

  if (const auto *frames = Array(data, "frames"))
    for (const auto &value : *frames) {
      if (!value.is_object())
        continue;

      const auto &entry = value.as_object();
      const auto time = Time(entry, "validTime");
      if (time > 0)
        result.frames.push_back({time, Time(entry, "updatedAt")});
    }

  SortFrames(result.frames);

  if (const auto *daily = Array(data, "daily"))
    for (const auto &value : *daily) {
      if (!value.is_object())
        continue;

      const auto &entry = value.as_object();
      const auto layer_id = String(entry, "layerId");
      const auto date = Date(String(entry, "date"));
      if (IsSafeId(layer_id) && date > 0)
        result.daily.push_back({std::string{layer_id}, date,
                                Time(entry, "updatedAt")});
    }

  return result;
}

std::vector<ForecastFrame>
MergeFrames(std::span<const ForecastAvailability> days)
{
  std::vector<ForecastFrame> frames;
  for (const auto &day : days)
    frames.insert(frames.end(), day.frames.begin(), day.frames.end());

  SortFrames(frames);
  return frames;
}

std::vector<ForecastFrame>
MergeDailyFrames(std::span<const ForecastAvailability> days,
                 std::string_view layer_id)
{
  std::vector<ForecastFrame> frames;
  for (const auto &day : days)
    for (const auto &daily : day.daily)
      if (daily.layer_id == layer_id)
        frames.push_back({daily.date, daily.updated});

  SortFrames(frames);
  return frames;
}

TileGrant
ParseTileGrant(const boost::json::value &body,
               std::chrono::steady_clock::time_point now)
{
  const auto &data = Object(Data(body));

  const auto *templates_value = data.if_contains("tileTemplates");
  if (templates_value == nullptr)
    Malformed();

  const auto &templates = Object(*templates_value);

  TileGrant grant;
  grant.raster = SecureUrl(templates, "raster");
  grant.raster_daily = SecureUrl(templates, "rasterDaily");
  grant.satellite = SecureUrl(templates, "satellite");
  grant.radar = SecureUrl(templates, "radar");
  grant.satellite_status_url = SecureUrl(data, "satelliteStatusUrl");
  if (!grant.IsDefined())
    Malformed();

  const auto server_time = Integer(data, "serverTime", 0);
  const auto expires = Integer(data, "expiresAt", 0);
  if (server_time <= 0 || expires <= server_time ||
      expires - server_time > MAX_GRANT_SECONDS)
    Malformed();

  const auto lifetime = expires - server_time;

  auto renew = Integer(data, "refreshAfterSeconds", 0);
  if (renew <= 0 || renew >= lifetime)
    renew = lifetime / 2;

  grant.renew_at = now + std::chrono::seconds{renew};
  grant.expires_at = now + std::chrono::seconds{lifetime};
  return grant;
}

std::vector<ObservationSource>
ParseObservationStatus(const boost::json::value &body)
{
  std::vector<ObservationSource> sources;

  for (const auto &member : Object(body)) {
    if (!member.value().is_object())
      continue;

    const auto &entry = member.value().as_object();
    const auto *available = entry.if_contains("available");
    if (available == nullptr || !available->is_bool() ||
        !available->as_bool())
      continue;

    const auto type = String(entry, "type");
    if (type != "satellite"sv && type != "radar"sv)
      continue;

    const auto *bounds_value = entry.if_contains("bounds");
    if (bounds_value == nullptr || !bounds_value->is_object())
      continue;

    const auto &bounds = bounds_value->as_object();
    double south, north, west, east;
    if (!Number(bounds, "lat_min", south) ||
        !Number(bounds, "lat_max", north) ||
        !Number(bounds, "lon_min", west) ||
        !Number(bounds, "lon_max", east) ||
        south < -90 || north > 90 || south >= north ||
        west < -180 || west > 180 || east < -180 || east > 180)
      continue;

    /* an AngleRange cannot express the whole circle */
    if (east - west >= 360)
      east = west + 359.99;

    ObservationSource source;
    source.radar = type == "radar"sv;
    source.timestamp = Integer(entry, "timestamp", 0);
    if (source.timestamp <= 0)
      continue;

    double minutes;
    source.interval = Number(entry, "interval", minutes) &&
      minutes >= 1 && minutes <= 24 * 60
      ? unsigned(minutes * 60)
      : DEFAULT_OBSERVATION_INTERVAL;
    source.bounds = GeoBounds{
      GeoPoint{Angle::Degrees(west), Angle::Degrees(north)},
      GeoPoint{Angle::Degrees(east), Angle::Degrees(south)},
    };
    sources.push_back(source);
  }

  return sources;
}

const ObservationSource *
FindObservationSource(std::span<const ObservationSource> sources,
                      bool radar, const GeoPoint &location) noexcept
{
  const ObservationSource *best = nullptr;
  for (const auto &source : sources)
    if (source.radar == radar && source.bounds.IsInside(location) &&
        (best == nullptr || source.timestamp > best->timestamp))
      best = &source;

  return best;
}

AccountStatus
ParseAccountStatus(const boost::json::value &body)
{
  const auto &data = Object(Data(body));

  AccountStatus status;
  const auto state = String(data, "status");
  if (state == "active"sv)
    status.state = AccountStatus::State::ACTIVE;
  else if (state == "trial"sv)
    status.state = AccountStatus::State::TRIAL;
  else if (state == "expired"sv)
    status.state = AccountStatus::State::EXPIRED;

  const auto *has_access = data.if_contains("hasAccess");
  if (has_access == nullptr || !has_access->is_bool())
    Malformed();

  status.has_access = has_access->as_bool();
  status.expires = Time(data, "expiresAt");
  return status;
}

std::string
ParseProblemCode(std::string_view body) noexcept
{
  try {
    const auto value = boost::json::parse(body);
    if (!value.is_object())
      return {};
    return std::string{String(value.as_object(), "code")};
  } catch (...) {
    return {};
  }
}

} // namespace SkySight
