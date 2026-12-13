// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Geo/GeoBounds.hpp"
#include "ui/canvas/custom/GeoBitmap.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

namespace SkySight {

enum class ForecastTimeMode : uint8_t {
  AutoDefault,
  Fixed,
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

/** How far a preload has come. */
struct PreloadProgress {
  /** Tiles that were in the cache when the preload began. */
  unsigned cached = 0;

  /** Tiles to download; 0 while the forecast steps are loaded. */
  unsigned total = 0;

  /** Tiles that are done with, the failed ones included. */
  unsigned completed = 0;

  unsigned failed = 0;

  /**
   * Tiles that are left for another preload, because one preload
   * does not fetch more than so many.
   */
  unsigned left_out = 0;

  [[nodiscard]] constexpr unsigned GetReady() const noexcept {
    return cached + completed - failed;
  }

  /** All the tiles the pilot has asked for. */
  [[nodiscard]] constexpr unsigned GetWanted() const noexcept {
    return cached + total + left_out;
  }

  /** Is all of that on the device now that the preload has ended? */
  [[nodiscard]] constexpr bool IsComplete() const noexcept {
    return failed == 0 && left_out == 0;
  }
};

/**
 * One published step of a forecast, or one day of a daily forecast.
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
  /** Seconds between two observations until the server says. */
  static constexpr unsigned DEFAULT_LIVE_INTERVAL = 600;

  std::string id;
  std::string name;
  std::string description;

  /** The unit of the values, as text from the catalogue. */
  std::string units;

  /**
   * Changes when the rendering of the layer changes, which makes
   * cached tiles stale.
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

  /** Observations (satellite, rain radar) instead of a forecast? */
  bool live_layer = false;

  /**
   * The forecast steps published where the map is, oldest first.
   * Always empty for a live layer.
   */
  std::vector<ForecastFrame> frames;

  /**
   * Number of tile downloads queued or running for this layer
   * because the map wants them.
   */
  unsigned pending_downloads = 0;

  /** Number of forecast steps that tiles are being preloaded for. */
  unsigned pending_preload_steps = 0;
  unsigned zoom_min = 1;
  unsigned zoom_max = GeoBitmap::MAX_TILE_ZOOM;
  float alpha = 0.6f;

  /** Live layer: the time of the newest observation; 0 if unknown. */
  time_t last_update = 0;

  /** Live layer: seconds between two observations. */
  unsigned live_interval = DEFAULT_LIVE_INTERVAL;

  /** Live layer: where the newest observation has data. */
  GeoBounds live_bounds = GeoBounds::Invalid();

  time_t forecast_time = 0;
  ForecastTimeMode forecast_time_mode = ForecastTimeMode::AutoDefault;

  Layer() = default;

  Layer(std::string _id, std::string _name, std::string _description,
        bool _live_layer,
        unsigned _zoom_min = 1,
        unsigned _zoom_max = GeoBitmap::MAX_TILE_ZOOM,
        float _alpha = 0.6f) noexcept
    :id(std::move(_id)),
     name(std::move(_name)),
     description(std::move(_description)),
     live_layer(_live_layer),
     zoom_min(_zoom_min),
     zoom_max(_zoom_max),
     alpha(_alpha) {}

  /** Carry what is not part of the catalogue over to a new copy. */
  void CopyRuntimeStateFrom(const Layer &other) {
    frames = other.frames;
    pending_downloads = other.pending_downloads;
    pending_preload_steps = other.pending_preload_steps;
    last_update = other.last_update;
    live_interval = other.live_interval;
    live_bounds = other.live_bounds;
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
    return live_layer;
  }

  [[nodiscard]] bool UsesAutomaticForecastTime() const noexcept {
    return forecast_time_mode == ForecastTimeMode::AutoDefault;
  }

  [[nodiscard]] const ForecastFrame *
  FindFrame(time_t time) const noexcept {
    const auto i = std::find_if(frames.begin(), frames.end(),
                                [time](const auto &candidate) {
                                  return candidate.time == time;
                                });
    return i != frames.end() ? &*i : nullptr;
  }

  [[nodiscard]] bool ShouldShowUpdating() const noexcept {
    return pending_downloads > 0;
  }

  bool operator==(std::string_view other) const noexcept {
    return !other.empty() && id == other;
  }
};

/** One tile of one forecast step of a layer. */
struct ForecastTile {
  const Layer *layer;

  /** Which of Layer::levels; ignored for a layer without levels. */
  unsigned level;

  ForecastFrame frame;
  GeoBitmap::TileData tile;

  friend bool operator==(const ForecastTile &a,
                         const ForecastTile &b) noexcept {
    return a.layer == b.layer && a.level == b.level &&
      a.frame.time == b.frame.time &&
      a.frame.updated == b.frame.updated && a.tile == b.tile;
  }
};

} // namespace SkySight
