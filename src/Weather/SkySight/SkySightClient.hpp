// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Layers.hpp"
#include "SkySightCache.hpp"
#include "MapWindow/OverlayLimits.hpp"
#include "Geo/GeoBounds.hpp"
#include "Geo/GeoPoint.hpp"
#include "time/RoughTime.hpp"
#include "ui/canvas/custom/GeoBitmap.hpp"
#include "system/Path.hpp"
#include "ui/event/PeriodicTimer.hpp"
#include "util/StaticString.hxx"

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace SkySight { struct AccountStatus; }
class CurlGlobal;
struct PageLayout;
class Path;
class SkySightAPI;

class SkySightClient final {
  static constexpr unsigned TILE_RANGE_OFFSET = 2;
  static constexpr unsigned TILE_OVERLAY_COUNT =
    (2 * TILE_RANGE_OFFSET + 1) * (2 * TILE_RANGE_OFFSET + 1);
  static_assert(TILE_OVERLAY_COUNT <= MapWindowOverlay::MAX_MAP_OVERLAYS);

  std::unique_ptr<SkySightAPI> api;
  SkySight::Layer *active_layer = nullptr;
  SkySight::Layer *displayed_layer = nullptr;
  bool cleanup_pending = true;
  bool throttle_notification_active = false;

  /** Is the progress bar of a preload on the map? */
  bool preload_progress_visible = false;
  bool manual_update_requested = false;

  /**
   * What the tiles on the map were planned for; see
   * DisplayTileLayer().
   */
  time_t planned_time = 0;
  time_t planned_updated = 0;
  GeoBounds planned_bounds = GeoBounds::Invalid();
  std::vector<GeoBitmap::TileData> planned_tiles;

  /**
   * The forecast time the pilot has chosen on the page; 0 if the
   * page follows the clock.  See ApplyPageOverlay().
   */
  time_t page_time = 0;

  /** What SkySightAPI::SetNeighbourTiles() was last told. */
  std::vector<SkySight::ForecastTile> planned_neighbours;

  /** Is #planned_neighbours still what the downloads are for? */
  bool neighbours_planned = false;

  unsigned logged_tile_count = 0;
  std::array<std::string, TILE_OVERLAY_COUNT> tile_filenames;
  std::array<GeoBitmap::TileData, TILE_OVERLAY_COUNT> tile_coordinates;
  std::array<time_t, TILE_OVERLAY_COUNT> tile_timestamps{};

  /** The account trouble the pilot was last told about. */
  StaticString<128> notified_status;

  std::chrono::steady_clock::time_point next_cleanup_check;
  UI::PeriodicTimer request_timer;

public:
  explicit SkySightClient(CurlGlobal &curl);
  ~SkySightClient();

  /** Stop polling and cancel network work before teardown. */
  void BeginShutdown() noexcept;

  /**
   * Start over with the account in the profile; call this after the
   * pilot has connected or disconnected.
   */
  void Init();

  [[nodiscard]] static AllocatedPath GetCachePath() noexcept;

  std::size_t NumLayers() const noexcept;
  const SkySight::Layer *GetLayer(std::size_t index) const noexcept;

  /**
   * The offset of the pilot's clock, to show forecast times with.
   * Used only at the UI edge; internal state stays UTC.
   */
  [[nodiscard]] RoughTimeDelta GetForecastDisplayOffset() const noexcept;

  /**
   * Where forecast steps and observations are wanted for: the centre
   * of the map, or the aircraft if there is no map.
   */
  [[nodiscard]] GeoPoint GetForecastLocation() const noexcept;

  std::size_t NumSelectedLayers() const noexcept;
  const SkySight::Layer *GetSelectedLayer(std::size_t index) const noexcept;
  const SkySight::Layer *GetSelectedLayer(std::string_view id) const noexcept;
  bool IsSelectedLayer(std::string_view id) const noexcept;
  bool SelectedLayersFull() const noexcept;
  bool AddSelectedLayer(std::string_view id);
  bool RemoveSelectedLayer(std::string_view id);
  bool HasForecastLayers() const noexcept;
  void RefreshCatalog() noexcept;

  /**
   * Download the forecasts of one selected layer for the next
   * eight hours and the area around the map centre, to fly without
   * a network.
   *
   * @return false if that is not possible now
   */
  bool PreloadForecast(std::string_view id) noexcept;

  /** Like PreloadForecast(), for all selected forecast layers. */
  bool PreloadAllForecasts() noexcept;

  [[nodiscard]] bool IsPreloading() const noexcept;
  void CancelPreload() noexcept;

  /**
   * The number of files PreloadAllForecasts() would download, as
   * far as is known now.
   */
  [[nodiscard]] unsigned GetPreloadFileCount() const noexcept;

  [[nodiscard]] unsigned GetSelectedForecastLayerCount() const noexcept;
  [[nodiscard]] SkySightCache::Usage GetCacheUsage() const noexcept;
  [[nodiscard]] SkySightCache::Usage ClearDownloadedData() noexcept;

  /** Is this device connected to a SkySight account? */
  bool IsConnected() const noexcept;

  /**
   * Has the server turned the connection down?  Then the pilot has
   * to connect again.
   */
  bool NeedsReconnect() const noexcept;

  /**
   * What the server last said about the subscription; its state is
   * UNKNOWN until it was asked.
   */
  const SkySight::AccountStatus &GetAccountStatus() const noexcept;

  /**
   * Ask the server about the subscription.  GetAccountStatus() has
   * the answer a little later.
   */
  void RequestAccountStatus() noexcept;
  bool IsAutoUpdateEnabled() const noexcept;
  void OnAutoUpdateChanged() noexcept;

  /** May tiles for the layer on the map be downloaded now? */
  bool IsDownloadAllowed() const noexcept {
    return IsAutoUpdateEnabled() || manual_update_requested;
  }

  bool IsThrottled() const noexcept;

  /**
   * @return a translated explanation why the server does not serve
   * this account, or an empty string if it does
   */
  StaticString<128> GetStatusMessage() const noexcept;

  bool IsLiveViewUpdating(std::string_view layer_id) const noexcept;
  bool HasDownloadActivity() const noexcept;

  /** Is the list of forecast steps being loaded? */
  bool IsLoadingForecastSteps() const noexcept;

  time_t GetThrottleRemainingSeconds() const noexcept;

  /**
   * Seconds until the list of forecast steps is asked for again
   * after a failure; 0 if no retry is pending.
   */
  time_t GetForecastRetryRemainingSeconds() const noexcept;

  std::string_view GetActiveLayerId() const noexcept;
  std::string_view GetDisplayedLayerId() const noexcept;

  /**
   * @param request_update download what the map needs even if
   * automatic updates are switched off
   */
  bool SetLayerActive(std::string_view id, bool request_update=false);
  void ApplyPageOverlay(const PageLayout &page) noexcept;
  void DeactivateLayer();

  /**
   * Show the next higher (+1) or lower (-1) level of the layer on
   * the map, and stop following the altitude of the aircraft.
   *
   * @return false if there is no such level
   */
  bool StepLevel(int delta) noexcept;

  /**
   * Let the level of the layer on the map follow the altitude of
   * the aircraft again.
   */
  void ResumeAutoLevel() noexcept;
  void Render();

  void ReloadSelectedLayersFromProfile();
  void OnLayerCatalogChanged(std::string_view active_id,
                             std::string_view displayed_id) noexcept;
  void OnDataUpdated() noexcept;
  void OnForecastThrottled() noexcept;
  void OnAccountStatusChanged() noexcept;
  void OnForecastResumed() noexcept;
  void OnPreloadProgress(const SkySight::PreloadProgress &progress) noexcept;
  void OnPreloadFinished(const SkySight::PreloadProgress &progress) noexcept;
  void OnPreloadFailed() noexcept;
  void OnPreloadCancelled() noexcept;

private:
  bool AddSelectedLayer(std::string_view id, bool save_profile);
  void MaybeCleanupFiles() noexcept;
  void SaveSelectedLayers() const;
  [[nodiscard]] bool CleanupFiles() noexcept;
  void ResetTiles() noexcept;

  /** Show @p level of the layer on the map, which has levels. */
  void SetLevel(unsigned level) noexcept;

  /**
   * Move the layer on the map to the level of the aircraft if the
   * pilot has not chosen one.
   */
  void UpdateAutoLevel() noexcept;

  bool UpdateActiveLayer(unsigned index, Path path,
                         const GeoBitmap::TileData &tile, time_t time);

  /**
   * Have the tiles fetched that one press of an arrow on the time
   * row or the layer row of the weather controls would put on the
   * map: the forecast steps before and after, and the layers before
   * and after in the pilot's list.  Only the tiles on the screen
   * are fetched.  Stepping through a forecast then shows each
   * picture at once.
   */
  void UpdateNeighbourTiles(const MapWindowProjection &projection,
                            const GeoBounds &map_bounds) noexcept;

  bool DisplayTileLayer();
};
