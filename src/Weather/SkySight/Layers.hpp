// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/canvas/custom/GeoBitmap.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace SkySight {

enum class LiveMetadataSupport : uint8_t {
  Unknown,
  Supported,
  Unsupported,
};

enum class ForecastTimeMode : uint8_t {
  AutoDefault,
  Fixed,
};

enum class ForecastMetadataIntent : uint8_t {
  Idle,
  Refresh,
  ActiveDefault,
  PreloadAll,
};

enum class ForecastProgressPhase : uint8_t {
  Metadata,
  Download,
  Decode,
  Throttled,
  RetryWait,
  Complete,
};

struct ForecastProgress {
  ForecastProgressPhase phase = ForecastProgressPhase::Metadata;
  unsigned total = 0;
  unsigned completed = 0;
  unsigned failed = 0;
  unsigned retry_seconds = 0;
};

struct LegendColor {
  uint8_t red = 0;
  uint8_t green = 0;
  uint8_t blue = 0;

  constexpr LegendColor() noexcept = default;

  constexpr LegendColor(uint8_t _red, uint8_t _green,
                         uint8_t _blue) noexcept
    :red(_red), green(_green), blue(_blue) {}
};

struct ForecastDatafile {
  time_t time = 0;
  std::string link;

  ForecastDatafile() = default;

  ForecastDatafile(time_t _time, std::string _link) noexcept
    :time(_time), link(std::move(_link)) {}
};

/**
 * One published step of a forecast, or one day of a daily forecast
 * (SkySight API v2).
 */
struct ForecastFrame {
  /** The valid time; 00:00 UTC of its date for a daily forecast. */
  time_t time = 0;

  /** When this step was published; 0 if unknown. */
  time_t updated = 0;
};

/**
 * One altitude of a forecast that the server publishes altitude by
 * altitude, as a layer for each.
 */
struct LayerLevel {
  /** Altitude MSL [m]. */
  unsigned altitude = 0;

  /** The server's layer for this altitude. */
  std::string id;

  /** See Layer::revision. */
  unsigned revision = 0;
};

/**
 * Pick the level for an aircraft at @p altitude [m MSL]: the closest
 * one.  Around the middle between two levels the choice stays with
 * @p current, or it would flip back and forth while the aircraft
 * bobs up and down there.
 *
 * @return an index into @p levels; 0 if that is empty
 */
[[nodiscard]] inline unsigned
ChooseLevel(const std::vector<LayerLevel> &levels, double altitude,
            unsigned current) noexcept
{
  /* how far [m] beyond the middle the aircraft has to be */
  static constexpr double HYSTERESIS = 100;

  const auto distance = [&levels, altitude](unsigned i) noexcept {
    return std::abs(double(levels[i].altitude) - altitude);
  };

  unsigned closest = 0;
  for (unsigned i = 1; i < levels.size(); ++i)
    if (distance(i) < distance(closest))
      closest = i;

  if (current >= levels.size() || current == closest)
    return closest;

  /* ... but no more than a quarter of the way from one level to the
     other, or levels close to each other would never be left */
  const double gap = std::abs(double(levels[current].altitude) -
                              double(levels[closest].altitude));
  const double hysteresis = std::min(HYSTERESIS, gap / 4);

  return distance(current) - distance(closest) <= 2 * hysteresis
    ? current
    : closest;
}

struct Layer {
  std::string id;
  std::string name;
  std::string description;

  /** The unit of the values, as text from the catalogue (API v2). */
  std::string units;

  /**
   * Changes when the rendering of the layer changes, which makes
   * cached tiles stale (API v2).
   */
  unsigned revision = 0;

  /** One forecast for each day instead of one for each step? */
  bool daily = false;

  /**
   * The altitudes this forecast has, lowest first; empty for a
   * forecast without altitudes.  The map shows one of them at a time.
   */
  std::vector<LayerLevel> levels;

  /** The index of the level on the map. */
  unsigned level = 0;

  /** Does #level follow the altitude of the aircraft? */
  bool level_auto = true;

  std::string projection;
  std::string data_type;
  std::map<float, LegendColor> legend;
  std::vector<ForecastDatafile> forecast_datafiles;
  time_t from = 0;
  time_t to = 0;
  time_t mtime = 0;
  bool requires_auth = false;
  ForecastMetadataIntent forecast_metadata_intent =
    ForecastMetadataIntent::Idle;
  /** A downloaded forecast file is being decoded into an overlay image. */
  bool decoding = false;
  bool tile_layer = false;
  bool live_layer = false;
  /** Number of queued/download/decode jobs still outstanding. */
  unsigned pending_downloads = 0;
  unsigned zoom_min = 1;
  unsigned zoom_max = GeoBitmap::MAX_TILE_ZOOM;
  float alpha = 0.6f;
  time_t last_update = 0;
  /** The current live timestamp was discovered by a successful tile probe. */
  bool live_timestamp_from_probe = false;
  /** Latest /data/last_updated request start for this live layer. */
  time_t last_update_request = 0;
  /** Whether /data/last_updated actually returns this pseudo-layer. */
  LiveMetadataSupport live_metadata_support = LiveMetadataSupport::Unknown;
  time_t forecast_time = 0;
  ForecastTimeMode forecast_time_mode = ForecastTimeMode::AutoDefault;

  Layer() = default;

  Layer(std::string _id, std::string _name, std::string _description,
        bool _requires_auth, bool _live_layer, bool _tile_layer,
        unsigned _zoom_min = 1,
        unsigned _zoom_max = GeoBitmap::MAX_TILE_ZOOM,
        float _alpha = 0.6f) noexcept
    :id(std::move(_id)),
     name(std::move(_name)),
     description(std::move(_description)),
     requires_auth(_requires_auth),
     tile_layer(_tile_layer),
     live_layer(_live_layer),
     zoom_min(_zoom_min),
     zoom_max(_zoom_max),
     alpha(_alpha) {}

  void CopyRuntimeStateFrom(const Layer &other) {
    forecast_datafiles = other.forecast_datafiles;
    from = other.from;
    to = other.to;
    mtime = other.mtime;
    forecast_metadata_intent = other.forecast_metadata_intent;
    decoding = other.decoding;
    pending_downloads = other.pending_downloads;
    last_update = other.last_update;
    live_timestamp_from_probe = other.live_timestamp_from_probe;
    last_update_request = other.last_update_request;
    live_metadata_support = other.live_metadata_support;
    forecast_time = other.forecast_time;
    forecast_time_mode = other.forecast_time_mode;

    level_auto = other.level_auto;
    if (other.level < other.levels.size())
      for (unsigned i = 0; i < levels.size(); ++i)
        if (levels[i].altitude == other.levels[other.level].altitude)
          level = i;
  }

  [[nodiscard]] bool HasLevels() const noexcept {
    return !levels.empty();
  }

  /**
   * What the server calls this layer: the name its tiles are asked
   * for and cached under.  For a layer with levels this is the name
   * of level @p i.
   */
  [[nodiscard]] std::string_view GetTileLayerId(unsigned i) const noexcept {
    return i < levels.size() ? std::string_view{levels[i].id} : id;
  }

  /** The tile layer of the level on the map. */
  [[nodiscard]] std::string_view GetTileLayerId() const noexcept {
    return GetTileLayerId(level);
  }

  /** The #revision of GetTileLayerId(i). */
  [[nodiscard]] unsigned GetTileRevision(unsigned i) const noexcept {
    return i < levels.size() ? levels[i].revision : revision;
  }

  [[nodiscard]] bool SupportsLiveTiles() const noexcept {
    return live_layer && tile_layer;
  }

  [[nodiscard]] bool HasKnownLiveTimestamp() const noexcept {
    return SupportsLiveTiles() && last_update > 0;
  }

  [[nodiscard]] bool UsesAutomaticForecastTime() const noexcept {
    return forecast_time_mode == ForecastTimeMode::AutoDefault;
  }

  [[nodiscard]] bool HasPendingForecastMetadata() const noexcept {
    return forecast_metadata_intent != ForecastMetadataIntent::Idle;
  }

  void RequestForecastMetadata(ForecastMetadataIntent intent) noexcept {
    if (intent > forecast_metadata_intent)
      forecast_metadata_intent = intent;
  }

  void ClearForecastMetadataRequest() noexcept {
    forecast_metadata_intent = ForecastMetadataIntent::Idle;
  }

  [[nodiscard]] const ForecastDatafile *
  FindDatafile(time_t time) const noexcept {
    const auto i = std::find_if(forecast_datafiles.begin(),
                                forecast_datafiles.end(),
                                [time](const auto &candidate) {
                                  return candidate.time == time;
                                });
    return i != forecast_datafiles.end() ? &*i : nullptr;
  }

  /**
   * Forecast layers may keep metadata loading in the background while cached
   * steps or rendered data are already usable in the UI.
   */
  [[nodiscard]] bool HasUsableForecastData() const noexcept {
    return !SupportsLiveTiles() && (!forecast_datafiles.empty() || mtime != 0);
  }

  /**
   * A forecast layer is only shown as "updating" for metadata fetches if no
   * cached data is usable yet; active downloads/decodes are always busy.
   */
  [[nodiscard]] bool ShouldShowUpdating() const noexcept {
    return decoding || pending_downloads > 0 ||
      (HasPendingForecastMetadata() && !HasUsableForecastData());
  }

  [[nodiscard]] bool
  IsLiveMetadataPollDue(time_t now, time_t initial_interval,
                        time_t regular_interval) const noexcept
  {
    if (live_metadata_support == LiveMetadataSupport::Unsupported)
      return false;

    const auto interval = last_update != 0
      ? regular_interval
      : initial_interval;
    return last_update_request == 0 ||
      now >= last_update_request + interval;
  }

  bool operator==(std::string_view other) const noexcept {
    return !other.empty() && id == other;
  }
};

} // namespace SkySight
