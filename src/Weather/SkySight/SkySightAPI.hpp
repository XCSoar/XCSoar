// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Layers.hpp"
#include "Parse.hpp"
#include "SkySightCache.hpp"
#include "Geo/GeoPoint.hpp"
#include "system/Path.hpp"
#include "ui/canvas/custom/GeoBitmap.hpp"

#include <boost/json.hpp>

#include <cstdint>
#include <ctime>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

class CurlGlobal;
class SkySightClient;
class SkySightRequest;

/**
 * What the SkySight client knows: the layer catalogue, the forecast
 * steps published where the map is, and the latest observations.
 * It decides when to ask the server again; #SkySightRequest does the
 * asking.
 */
class SkySightAPI final {
  SkySightClient &owner;
  std::unique_ptr<SkySightRequest> request;
  std::vector<SkySight::Layer> layers;
  std::vector<std::string> selected_layer_ids;
  const AllocatedPath cache_path;

  /**
   * What FindSupersededTile() found in the cache for the forecast
   * step it was asked about last.  The map asks for every tile it
   * draws, and listing the cache directory each time would be too
   * slow.
   */
  struct SupersededTiles {
    std::string layer_id;
    unsigned revision = 0;
    time_t time = 0, updated = 0;
    std::map<SkySightCache::TileKey, time_t> publications;
  } superseded_tiles;

  /** What is published, by UTC day (its 00:00). */
  std::map<time_t, SkySight::ForecastAvailability> availability;

  /** The UTC days the current round has yet to ask about. */
  std::deque<time_t> availability_queue;

  /** Where the current or last round asked about. */
  GeoPoint availability_location = GeoPoint::Invalid();

  /** When the current or last round began. */
  time_t last_availability_request = 0;

  /** Failed requests of the current round. */
  unsigned availability_failures = 0;

  bool availability_loaded = false;

  /** The pilot has asked for something that needs a fresh list. */
  bool availability_refresh_requested = false;

  std::vector<SkySight::ObservationSource> observation_sources;
  time_t last_observation_request = 0;
  bool observations_loaded = false;

  enum class PreloadPhase : uint8_t {
    IDLE,

    /** Fresh forecast steps have been asked for. */
    WAITING,

    /** The request for fresh forecast steps is under way. */
    STEPS,

    DOWNLOAD,
  } preload_phase = PreloadPhase::IDLE;

  /** The layers to preload once the forecast steps are here. */
  std::set<std::string, std::less<>> preload_layers;

  /**
   * The centre of the area the preload under way is for: the map
   * centre when the pilot asked for it.  The map may have moved on.
   */
  GeoPoint preload_location = GeoPoint::Invalid();

  /** When the preload under way was asked for. */
  time_t preload_started = 0;

  SkySight::PreloadProgress preload_progress;

public:
  SkySightAPI(SkySightClient &_owner, CurlGlobal &curl, Path _cache_path);
  ~SkySightAPI();

  /** Cancel downloads before UI/curl teardown. */
  void BeginShutdown() noexcept;

  /** Take the account from the profile (again). */
  void Configure();

  bool IsConnected() const noexcept;
  bool NeedsReconnect() const noexcept;
  const SkySight::AccountStatus &GetAccountStatus() const noexcept;

  /** Ask the server; OnAccountStatus() is called with the answer. */
  void RequestAccountStatus() noexcept;
  bool IsThrottled() const noexcept;

  time_t GetThrottleRemainingSeconds() const noexcept;

  /**
   * Seconds until the list of forecast steps is asked for again
   * after a failure; 0 if no retry is pending.
   */
  time_t GetAvailabilityRetryRemainingSeconds() const noexcept;

  /** Is the list of forecast steps being loaded? */
  bool IsLoadingAvailability() const noexcept {
    return !availability_queue.empty();
  }

  void Poll() noexcept;

  std::size_t NumLayers() const noexcept;

  const SkySight::Layer *GetLayer(std::size_t index) const noexcept;
  const SkySight::Layer *GetLayer(std::string_view id) const noexcept;
  SkySight::Layer *GetLayer(std::string_view id) noexcept;
  std::size_t NumSelectedLayers() const noexcept {
    return selected_layer_ids.size();
  }

  const SkySight::Layer *GetSelectedLayer(std::size_t index) const noexcept;
  const SkySight::Layer *GetSelectedLayer(std::string_view id) const noexcept;
  SkySight::Layer *GetSelectedLayer(std::string_view id) noexcept;
  bool IsSelectedLayer(std::string_view id) const noexcept;
  bool SelectedLayersFull() const noexcept;
  bool AddSelectedLayer(std::string_view id);
  bool RemoveSelectedLayer(std::string_view id) noexcept;
  void ClearSelectedLayers() noexcept;

  /**
   * The cache file of a tile.
   *
   * @param level which of SkySight::Layer::levels; ignored for a
   * layer without levels
   * @param time the valid time of the forecast step or the time of
   * the observation
   * @param updated the publication time of the forecast step; 0 for
   * an observation
   */
  AllocatedPath GetTilePath(const SkySight::Layer &layer, unsigned level,
                            time_t time, time_t updated,
                            const GeoBitmap::TileData &tile) const;

  /** GetTilePath() for the level on the map. */
  AllocatedPath GetTilePath(const SkySight::Layer &layer, time_t time,
                            time_t updated,
                            const GeoBitmap::TileData &tile) const {
    return GetTilePath(layer, layer.level, time, updated, tile);
  }

  /**
   * The cache file of the same tile from a publication of the
   * forecast step that has been superseded.  The map shows it
   * until the tile of the publication @p updated has been
   * downloaded: an earlier forecast for the same time of day is
   * better than none.
   *
   * @return nullptr if there is no such file
   */
  [[nodiscard]] AllocatedPath
  FindSupersededTile(const SkySight::Layer &layer, time_t time,
                     time_t updated,
                     const GeoBitmap::TileData &tile) noexcept;

  /**
   * A tile in the cache could not be put on the map.  If its file
   * does not even begin like an image, delete it: for as long as it
   * is there, the tile is taken for downloaded and never asked for
   * again.  Any other file stays.  The fault may be with the
   * graphics system, and a file that is deleted whenever it cannot
   * be shown may be downloaded over and over.
   *
   * @param path a cache file, see GetTilePath()
   */
  void DiscardUnreadableTile(Path path) noexcept;

  /**
   * Download a tile for the map unless it is on its way; see
   * GetTilePath().
   */
  void EnsureTile(const SkySight::Layer &layer, time_t time, time_t updated,
                  const GeoBitmap::TileData &tile) noexcept;

  /** Forget the tiles the map has asked for. */
  void CancelTileDownloads() noexcept;

  /**
   * Say which tiles the pilot is likely to look at next, such as
   * the forecast steps before and after the one on the map.  Those
   * that are not in the cache are downloaded after the tiles for
   * the map.  The ones asked for with an earlier call that are not
   * among @p tiles are forgotten.
   *
   * @return the number of downloads this call has added
   */
  unsigned
  SetNeighbourTiles(const std::vector<SkySight::ForecastTile> &tiles) noexcept;

  /**
   * Download the forecasts of the next eight hours around the map
   * centre, for a flight without a network.  The progress is
   * reported to SkySightClient::OnPreloadProgress().
   *
   * @param layer_id a selected forecast layer, or empty for all of
   * them
   * @return false if there is nothing to preload or no way to
   */
  bool StartPreload(std::string_view layer_id) noexcept;

  void CancelPreload() noexcept;

  [[nodiscard]] bool IsPreloading() const noexcept {
    return preload_phase != PreloadPhase::IDLE;
  }

  /**
   * The number of tiles StartPreload() would download, going by the
   * forecast steps known now.
   */
  [[nodiscard]] unsigned
  CountPreloadTiles(std::string_view layer_id) const noexcept;
  void ReconcileTileDownloads(
    const std::set<std::string, std::less<>> &desired_keys) noexcept;
  [[nodiscard]] bool HasPendingTileDownloads() const noexcept;

  /** Ask for the list of forecast steps again soon. */
  void RequestAvailabilityRefresh() noexcept {
    availability_refresh_requested = true;
  }

  void PollLayers() noexcept;
  [[nodiscard]] SkySightCache::Usage ClearDownloadedData() noexcept;

  /* called by SkySightRequest */
  void OnAuthenticated() noexcept;
  void OnAccountRejected() noexcept;
  void OnAccountStatus() noexcept;
  void OnLayers(boost::json::value value) noexcept;
  void OnAvailability(time_t day, boost::json::value value) noexcept;
  void OnAvailabilityError(time_t day) noexcept;
  void OnTileGrant() noexcept;
  void OnObservationStatus(boost::json::value value) noexcept;
  void OnTileDownloadStateChanged() noexcept;
  void OnPreloadTileFinished(bool success) noexcept;
  void OnPreloadAborted() noexcept;
  void OnThrottle() noexcept;
  void OnThrottleEnded() noexcept;

private:
  static constexpr std::size_t MAX_SELECTED_LAYERS = 8;

  bool layers_loaded = false;
  time_t last_layers_request = 0;
  time_t last_layers_refresh = 0;
  bool shutting_down = false;
  [[gnu::pure]] AllocatedPath GetLayersCachePath() const noexcept;
  [[gnu::pure]] AllocatedPath
  GetAvailabilityCachePath(time_t day) const noexcept;
  void LoadCachedLayers() noexcept;
  void LoadCachedAvailability() noexcept;
  bool ParseLayers(const boost::json::value &value,
                   const char *error_context) noexcept;
  void StoreMetadataCache(Path path,
                          const boost::json::value &value) const noexcept;
  static void InitialiseLayers(std::vector<SkySight::Layer> &layers);

  [[nodiscard]] bool HasSelectedForecastLayer() const noexcept;
  void PollAvailability() noexcept;
  void RequestNextAvailability() noexcept;

  /** Give every forecast layer the steps from #availability. */
  void RebuildFrames();

  /**
   * Move the layers that follow the clock to the current step.
   *
   * @return true if the layer on the map has moved
   */
  bool UpdateAutomaticForecastTimes() noexcept;

  void PollObservations() noexcept;

  /** The current round of requests for forecast steps is over. */
  void OnAvailabilityFinished(bool success) noexcept;

  /**
   * List the tiles to preload that are not in the cache, the
   * earliest forecast steps first.
   *
   * @param layer_ids the layers to preload
   * @param location the centre of the area to preload
   * @param cached the number of tiles that are in the cache already
   * @param left_out the number of tiles that are neither in the cache
   * nor in the list, because the list is as long as it may get
   * @param side_km the side of the square around @p location that
   * is preloaded, see SkySight::ChoosePreloadSide()
   */
  [[nodiscard]] std::vector<SkySight::ForecastTile>
  PlanPreload(const std::set<std::string, std::less<>> &layer_ids,
              GeoPoint location, unsigned &cached,
              unsigned &left_out, unsigned &side_km) const;

  /** The forecast layers StartPreload() means by @p layer_id. */
  [[nodiscard]] std::set<std::string, std::less<>>
  GetPreloadLayers(std::string_view layer_id) const;

  void BeginPreloadDownloads() noexcept;
  void FinishPreload() noexcept;

  /**
   * @return false if no preload was under way
   */
  bool ResetPreload() noexcept;

  /** End the preload and tell the pilot that it did not work. */
  void FailPreload() noexcept;

  /**
   * Take the newest observation where the map is from
   * #observation_sources.
   *
   * @return true if the layer has changed
   */
  bool UpdateLiveLayer(SkySight::Layer &layer) const noexcept;

  void UpdatePendingDownloads() noexcept;
};
