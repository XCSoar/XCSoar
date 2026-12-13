// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SkySightClient.hpp"
#include "SkySightCache.hpp"
#include "SkySightAPI.hpp"
#include "ForecastFormatter.hpp"
#include "ForecastUtils.hpp"
#include "LiveTileUtils.hpp"
#include "Parse.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Profile.hpp"
#include "Interface.hpp"
#include "Formatter/UserUnits.hpp"
#include "Language/Language.hpp"
#include "LogFile.hpp"
#include "Message.hpp"
#include "Weather/BackgroundDownloadProgress.hpp"
#include "Weather/MapOverlay/ControlsWidget.hpp"
#include "PageSettings.hpp"
#include "UIState.hpp"
#include "MainWindow.hpp"
#include "UIGlobals.hpp"
#include "LocalPath.hpp"
#include "MapWindow/GlueMapWindow.hpp"
#include "MapWindow/OverlayBitmap.hpp"
#include "system/FileUtil.hpp"
#include "thread/Debug.hpp"
#include "ui/canvas/Bitmap.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <exception>
#include <map>
#include <set>
#include <tuple>

namespace {

static constexpr auto CLEANUP_CHECK_INTERVAL = std::chrono::minutes{1};

void
MigrateCacheFiles(Path source_path, Path destination_path) noexcept
{
  if (!Directory::Exists(source_path))
    return;

  struct Visitor final : File::Visitor {
    const Path destination_path;

    explicit Visitor(Path _destination_path) noexcept
      :destination_path(_destination_path) {}

    void Visit(Path source_path, Path filename) override {
      const auto target_path = AllocatedPath::Build(destination_path, filename);
      if (File::ExistsAny(target_path))
        File::Delete(source_path);
      else
        File::Rename(source_path, target_path);
    }
  } visitor{destination_path};

  try {
    Directory::VisitFiles(source_path, visitor);
  } catch (...) {
    LogError(std::current_exception(), "SkySight cache migration failed");
    return;
  }

  // anything left behind, hidden files included, keeps the directory
  (void)Directory::RemoveEmpty(source_path);
}

#ifdef ENABLE_OPENGL

struct PrioritizedTile {
  GeoBitmap::TileData tile;
  unsigned priority;
};

struct CachedTile {
  /** The file of the newest publication. */
  AllocatedPath path;

  /**
   * The same tile from a publication of the forecast that has been
   * superseded, to be shown until #path has been downloaded;
   * nullptr if #path is on disk or there is no such file.
   */
  AllocatedPath superseded_path = nullptr;

  time_t timestamp = 0;

  /** Was #path downloaded? */
  bool exists = false;

  /**
   * Did the server say that it has no data for the tile to show?
   * That is recorded as an empty file, so the tile is not asked for
   * again.
   */
  bool empty = false;

  /** Is there a file to show? */
  [[nodiscard]] bool CanShow() const noexcept {
    return exists || superseded_path != nullptr;
  }

  /** The file to show, if CanShow(). */
  [[nodiscard]] Path GetShownPath() const noexcept {
    return exists ? Path{path} : Path{superseded_path};
  }
};

/** Remembers what was found on disk while one view is planned. */
class TileCacheIndex {
  using Key = std::tuple<time_t, unsigned, uint32_t, uint32_t>;

  SkySightAPI &api;
  const SkySight::Layer &layer;
  const time_t updated;
  std::map<Key, CachedTile> entries;

public:
  TileCacheIndex(SkySightAPI &_api, const SkySight::Layer &_layer,
                 time_t _updated) noexcept
    :api(_api), layer(_layer), updated(_updated) {}

  [[nodiscard]] const CachedTile &
  Find(const GeoBitmap::TileData &tile, time_t timestamp)
  {
    const Key key{timestamp, tile.zoom, tile.x, tile.y};
    auto [it, inserted] = entries.try_emplace(key);
    auto &cached = it->second;
    if (inserted) {
      cached.path = api.GetTilePath(layer, timestamp, updated, tile);
      cached.timestamp = timestamp;
      cached.exists = File::Exists(cached.path);
      if (!cached.exists)
        cached.superseded_path =
          api.FindSupersededTile(layer, timestamp, updated, tile);
      cached.empty = cached.CanShow() &&
        File::GetSize(cached.GetShownPath()) == 0;
    }

    return cached;
  }
};

struct TargetTile {
  GeoBitmap::TileData tile;
  bool exact_refresh_available;
};

struct DisplayTile {
  GeoBitmap::TileData tile;
  time_t timestamp;
  std::string path;
};

void
AppendUniqueTile(std::vector<DisplayTile> &items,
                 const DisplayTile &candidate)
{
  if (std::none_of(items.begin(), items.end(),
                   [&candidate](const auto &item) {
                     return item.tile == candidate.tile &&
                       item.path == candidate.path;
                   }))
    items.push_back(candidate);
}

/**
 * The tiles around @p base_tile that are on the screen, the ones in
 * the middle first.
 *
 * @param coverage where the layer has data, or invalid if it has
 * data everywhere
 */
[[nodiscard]] std::vector<GeoBitmap::TileData>
CollectVisibleTiles(const GeoBounds &map_bounds,
                    const GeoBitmap::TileData &base_tile,
                    const GeoBounds &coverage,
                    unsigned range)
{
  const int tiles_per_axis = 1 << base_tile.zoom;
  const auto normalize_x = [tiles_per_axis](int value) {
    int result = value % tiles_per_axis;
    if (result < 0)
      result += tiles_per_axis;

    return (uint32_t)result;
  };

  std::vector<PrioritizedTile> candidates;
  const auto diameter = 2 * range + 1;
  candidates.reserve(diameter * diameter);
  const int tile_range = int(range);
  for (int dx = -tile_range; dx <= tile_range; ++dx) {
    for (int dy = -tile_range; dy <= tile_range; ++dy) {
      const int y = int(base_tile.y) + dy;
      if (y < 0 || y >= tiles_per_axis)
        continue;

      const GeoBitmap::TileData tile{
        base_tile.zoom,
        normalize_x(int(base_tile.x) + dx),
        (uint32_t)y,
      };
      const auto tile_bounds = GeoBitmap::GetBounds(tile);
      if (!tile_bounds.Overlaps(map_bounds) ||
          (coverage.IsValid() && !tile_bounds.Overlaps(coverage)))
        continue;

      candidates.push_back({tile, unsigned(dx * dx + dy * dy)});
    }
  }

  std::stable_sort(candidates.begin(), candidates.end(),
                   [](const auto &a, const auto &b) {
                     return a.priority < b.priority;
                   });

  std::vector<GeoBitmap::TileData> result;
  result.reserve(candidates.size());
  for (const auto &candidate : candidates)
    if (std::find(result.begin(), result.end(), candidate.tile) ==
        result.end())
      result.push_back(candidate.tile);

  return result;
}

[[nodiscard]] bool
IsSameTileSequence(const std::vector<GeoBitmap::TileData> &a,
                   const std::vector<GeoBitmap::TileData> &b) noexcept
{
  return a.size() == b.size() &&
    std::equal(a.begin(), a.end(), b.begin());
}

[[nodiscard]] constexpr bool
IsSameBounds(const GeoBounds &a, const GeoBounds &b) noexcept
{
  return a.GetWest() == b.GetWest() && a.GetEast() == b.GetEast() &&
    a.GetSouth() == b.GetSouth() && a.GetNorth() == b.GetNorth();
}

#endif

} // namespace
SkySightClient::SkySightClient(CurlGlobal &curl)
  :api(std::make_unique<SkySightAPI>(*this, curl, GetCachePath())),
   request_timer([this]{
     MaybeCleanupFiles();
     api->Poll();
     UpdateAutoLevel();
   })
{
  Init();
}

SkySightClient::~SkySightClient()
{
  BeginShutdown();
}

void
SkySightClient::BeginShutdown() noexcept
{
  request_timer.Cancel();
  if (api != nullptr)
    api->BeginShutdown();
}

AllocatedPath
SkySightClient::GetCachePath() noexcept
{
  const auto weather_path = MakeCacheDirectory("weather");
  auto skysight_path = AllocatedPath::Build(weather_path, "skysight");
  try {
    Directory::Create(skysight_path);
  } catch (...) {
    LogError(std::current_exception(), "SkySight cache directory creation failed");
  }
  return skysight_path;
}

void
SkySightClient::Init()
{
  request_timer.Cancel();

  const auto cache_path = GetCachePath();
  MigrateCacheFiles(AllocatedPath::Build(::GetCachePath(), "skysight"),
                    cache_path);
  MigrateCacheFiles(AllocatedPath::Build(LocalPath("weather"), "skysight"),
                    cache_path);
  cleanup_pending = !CleanupFiles();
  next_cleanup_check = std::chrono::steady_clock::now() +
    CLEANUP_CHECK_INTERVAL;

  ResetTiles();
  active_layer = nullptr;
  manual_update_requested = false;
  notified_status.clear();

  api->Configure();
  ReloadSelectedLayersFromProfile();
  api->PollLayers();
  if (IsConnected())
    request_timer.Schedule(std::chrono::seconds{1});
}

void
SkySightClient::MaybeCleanupFiles() noexcept
{
  if (!cleanup_pending)
    return;

  const auto now = std::chrono::steady_clock::now();
  if (now < next_cleanup_check)
    return;

  next_cleanup_check = now + CLEANUP_CHECK_INTERVAL;
  cleanup_pending = !CleanupFiles();
}

bool
SkySightClient::CleanupFiles() noexcept
{
  return SkySightCache::Cleanup(GetCachePath());
}

std::size_t
SkySightClient::NumLayers() const noexcept
{
  return api->NumLayers();
}

const SkySight::Layer *
SkySightClient::GetLayer(std::size_t index) const noexcept
{
  return api->GetLayer(index);
}

RoughTimeDelta
SkySightClient::GetForecastDisplayOffset() const noexcept
{
  return CommonInterface::GetComputerSettings().utc_offset;
}

GeoPoint
SkySightClient::GetForecastLocation() const noexcept
{
  if (const auto *map = UIGlobals::GetMapIfActive(); map != nullptr) {
    const auto &projection = map->VisibleProjection();
    if (projection.IsValid())
      return projection.GetGeoScreenCenter();
  }

  const auto &basic = CommonInterface::Basic();
  return basic.location_available
    ? basic.location
    : GeoPoint::Invalid();
}

std::size_t
SkySightClient::NumSelectedLayers() const noexcept
{
  return api->NumSelectedLayers();
}

const SkySight::Layer *
SkySightClient::GetSelectedLayer(std::size_t index) const noexcept
{
  return api->GetSelectedLayer(index);
}

const SkySight::Layer *
SkySightClient::GetSelectedLayer(std::string_view id) const noexcept
{
  return api->GetSelectedLayer(id);
}

bool
SkySightClient::IsSelectedLayer(std::string_view id) const noexcept
{
  return api->IsSelectedLayer(id);
}

bool
SkySightClient::SelectedLayersFull() const noexcept
{
  return api->SelectedLayersFull();
}

bool
SkySightClient::IsConnected() const noexcept
{
  return api->IsConnected();
}

bool
SkySightClient::NeedsReconnect() const noexcept
{
  return api->NeedsReconnect();
}

const SkySight::AccountStatus &
SkySightClient::GetAccountStatus() const noexcept
{
  return api->GetAccountStatus();
}

void
SkySightClient::RequestAccountStatus() noexcept
{
  api->RequestAccountStatus();
}

bool
SkySightClient::IsAutoUpdateEnabled() const noexcept
{
  return CommonInterface::GetComputerSettings().weather.skysight.auto_update;
}

void
SkySightClient::OnAutoUpdateChanged() noexcept
{
  manual_update_requested = false;

  if (!IsAutoUpdateEnabled())
    api->CancelTileDownloads();

  OnDataUpdated();
}

bool
SkySightClient::IsThrottled() const noexcept
{
  return api->IsThrottled();
}

StaticString<128>
SkySightClient::GetStatusMessage() const noexcept
{
  StaticString<128> message;
  message.clear();

  if (api->NeedsReconnect())
    message.Format("SkySight: %s",
                   _("the connection has ended; connect again"));
  else if (const auto &status = api->GetAccountStatus();
           status.state != SkySight::AccountStatus::State::UNKNOWN &&
           !status.has_access)
    message.Format("SkySight: %s", _("the subscription is not active"));

  return message;
}

bool
SkySightClient::IsLiveViewUpdating(std::string_view layer_id) const noexcept
{
  return active_layer != nullptr && active_layer->id == layer_id &&
    active_layer->ShouldShowUpdating();
}

bool
SkySightClient::HasDownloadActivity() const noexcept
{
  return api->HasPendingTileDownloads();
}

bool
SkySightClient::IsLoadingForecastSteps() const noexcept
{
  return api->IsLoadingAvailability();
}

time_t
SkySightClient::GetThrottleRemainingSeconds() const noexcept
{
  return api->GetThrottleRemainingSeconds();
}

time_t
SkySightClient::GetForecastRetryRemainingSeconds() const noexcept
{
  return api->GetAvailabilityRetryRemainingSeconds();
}

std::string_view
SkySightClient::GetActiveLayerId() const noexcept
{
  return active_layer != nullptr
    ? std::string_view{active_layer->id}
    : std::string_view{};
}

std::string_view
SkySightClient::GetDisplayedLayerId() const noexcept
{
  return displayed_layer != nullptr
    ? std::string_view{displayed_layer->id}
    : std::string_view{};
}

bool
SkySightClient::AddSelectedLayer(std::string_view id)
{
  if (!AddSelectedLayer(id, true))
    return false;

  /* the pilot has just picked it: show its forecast steps soon */
  api->RequestAvailabilityRefresh();
  return true;
}

bool
SkySightClient::AddSelectedLayer(std::string_view id, bool save_profile)
{
  if (id.empty() || !api->AddSelectedLayer(id))
    return false;

  if (save_profile)
    SaveSelectedLayers();

  return true;
}

bool
SkySightClient::RemoveSelectedLayer(std::string_view id)
{
  if (!api->RemoveSelectedLayer(id))
    return false;

  SaveSelectedLayers();
  return true;
}

bool
SkySightClient::HasForecastLayers() const noexcept
{
  for (std::size_t i = 0; i < api->NumLayers(); ++i) {
    const auto *layer = api->GetLayer(i);
    if (layer != nullptr && !layer->SupportsLiveTiles())
      return true;
  }

  return false;
}

void
SkySightClient::RefreshCatalog() noexcept
{
  MaybeCleanupFiles();
  api->PollLayers();
}

bool
SkySightClient::PreloadForecast(std::string_view id) noexcept
{
  return !id.empty() && api->StartPreload(id);
}

bool
SkySightClient::PreloadAllForecasts() noexcept
{
  return api->StartPreload({});
}

bool
SkySightClient::IsPreloading() const noexcept
{
  return api->IsPreloading();
}

void
SkySightClient::CancelPreload() noexcept
{
  api->CancelPreload();
}

unsigned
SkySightClient::GetPreloadFileCount() const noexcept
{
  return api->CountPreloadTiles({});
}

unsigned
SkySightClient::GetSelectedForecastLayerCount() const noexcept
{
  unsigned count = 0;
  for (std::size_t i = 0; i < api->NumSelectedLayers(); ++i)
    if (const auto *layer = api->GetSelectedLayer(i);
        layer != nullptr && !layer->SupportsLiveTiles())
      ++count;

  return count;
}

SkySightCache::Usage
SkySightClient::GetCacheUsage() const noexcept
{
  return SkySightCache::GetUsage(GetCachePath());
}

SkySightCache::Usage
SkySightClient::ClearDownloadedData() noexcept
{
  ResetTiles();
  const auto deleted = api->ClearDownloadedData();
  OnDataUpdated();
  return deleted;
}

void
SkySightClient::ReloadSelectedLayersFromProfile()
{
  api->ClearSelectedLayers();

  /* a selection made with the old API names layers that no longer
     exist; AddSelectedLayer() drops those */
  const char *configured_layers = Profile::Get(ProfileKeys::SkySightSelectedLayers);
  if (configured_layers == nullptr || *configured_layers == '\0')
    return;

  std::string remaining{configured_layers};
  while (!remaining.empty()) {
    const auto split = remaining.find(',');
    const auto layer_id = remaining.substr(0, split);
    if (!layer_id.empty())
      (void)AddSelectedLayer(layer_id, false);

    if (split == std::string::npos)
      break;

    remaining.erase(0, split + 1);
  }
}

void
SkySightClient::SaveSelectedLayers() const
{
  std::string value;

  for (std::size_t i = 0; i < api->NumSelectedLayers(); ++i) {
    const auto *layer = api->GetSelectedLayer(i);
    if (layer == nullptr)
      continue;

    if (!value.empty())
      value.push_back(',');

    value += layer->id;
  }

  Profile::Set(ProfileKeys::SkySightSelectedLayers, value.c_str());
}

void
SkySightClient::OnLayerCatalogChanged(std::string_view active_id,
                                std::string_view displayed_id) noexcept
{
  active_layer = active_id.empty()
    ? nullptr
    : api->GetLayer(active_id);
  displayed_layer = displayed_id.empty()
    ? nullptr
    : api->GetLayer(displayed_id);

  /* these point into the old catalogue */
  planned_neighbours.clear();
  neighbours_planned = false;

  if (active_layer == nullptr) {
    ResetTiles();
  }
}

void
SkySightClient::ResetTiles() noexcept
{
#ifdef ENABLE_OPENGL
  /* only the slots this class has filled: the others are empty, or
     hold the tiles of the weather provider that is on the page */
  if (auto *map = UIGlobals::GetMap())
    for (unsigned i = 0; i < tile_filenames.size(); ++i)
      if (!tile_filenames[i].empty())
        map->SetOverlay(i, nullptr);
#endif

  for (std::size_t i = 0; i < tile_filenames.size(); ++i) {
    tile_filenames[i].clear();
    tile_coordinates[i] = {};
    tile_timestamps[i] = 0;
  }

  planned_time = 0;
  planned_updated = 0;
  planned_bounds.SetInvalid();
  planned_tiles.clear();
  neighbours_planned = false;
  logged_tile_count = 0;
  displayed_layer = nullptr;
}

/**
 * The level @p layer, which has levels, is to show: the one of the
 * aircraft unless the pilot has chosen another.
 */
[[gnu::pure]]
static unsigned
GetWantedLevel(const SkySight::Layer &layer) noexcept
{
  if (!layer.level_auto)
    return layer.level;

  const auto &basic = CommonInterface::Basic();
  if (!basic.NavAltitudeAvailable())
    /* stay where the aircraft was last seen */
    return layer.level;

  return SkySight::ChooseLevel(layer.levels, basic.nav_altitude,
                               layer.level);
}

bool
SkySightClient::SetLayerActive(std::string_view id, bool request_update)
{
  auto *layer = api->GetLayer(id);
  if (layer == nullptr)
    return false;

  if (!api->IsSelectedLayer(id) && !AddSelectedLayer(id))
    return false;

  if (active_layer != layer)
    api->CancelTileDownloads();

  active_layer = layer;
  if (layer->HasLevels())
    layer->level = GetWantedLevel(*layer);

  manual_update_requested = request_update;
  if (request_update && !layer->SupportsLiveTiles())
    /* the pilot asks for the latest forecast, which may have been
       published since the list of steps was loaded */
    api->RequestAvailabilityRefresh();

  ResetTiles();
  OnDataUpdated();
  return true;
}

void
SkySightClient::ApplyPageOverlay(const PageLayout &page) noexcept
{
  try {
    if (!page.UsesSkySightOverlay()) {
      if (!GetActiveLayerId().empty())
        DeactivateLayer();

      return;
    }

    const auto overlay_id = std::string_view{page.skysight_overlay.c_str()};
    auto *layer = api->GetLayer(overlay_id);
    if (layer == nullptr)
      return;

    const time_t fixed = time_t(page.skysight_time);

    /* the layers next to this one in the list are fetched for the
       time they would show on this page */
    page_time = page.skysight_time == PageLayout::SKYSIGHT_TIME_AUTO ||
      int64_t(fixed) != page.skysight_time
      ? 0
      : fixed;

    const bool automatic = layer->SupportsLiveTiles() ||
      page.skysight_time == PageLayout::SKYSIGHT_TIME_AUTO ||
      int64_t(fixed) != page.skysight_time;
    if (automatic) {
      layer->forecast_time_mode = SkySight::ForecastTimeMode::AutoDefault;
      layer->forecast_time = SkySight::ChooseAutomaticForecastTime(
        *layer, std::time(nullptr), GetForecastDisplayOffset());
    } else {
      layer->forecast_time_mode = SkySight::ForecastTimeMode::Fixed;
      layer->forecast_time = SkySight::GetForecastStepTime(
        *layer, fixed, GetForecastDisplayOffset());
      CommonInterface::SetUIState().weather.skysight.cursor_initialized =
        true;
    }

    if (GetActiveLayerId() != overlay_id)
      (void)SetLayerActive(overlay_id);
    else
      OnDataUpdated();
  } catch (...) {
    LogError(std::current_exception(), "SkySight page overlay selection failed");
  }
}

void
SkySightClient::SetLevel(unsigned level) noexcept
{
  if (level == active_layer->level)
    return;

  /* a tile of another level would look like a tile of this one that
     is merely out of date */
  api->CancelTileDownloads();
  active_layer->level = level;
  ResetTiles();
  OnDataUpdated();
  WeatherMapOverlay::RefreshControlsLabels();
}

bool
SkySightClient::StepLevel(int delta) noexcept
{
  if (active_layer == nullptr || !active_layer->HasLevels())
    return false;

  const int level = int(active_layer->level) + delta;
  if (level < 0 || level >= int(active_layer->levels.size()))
    return false;

  active_layer->level_auto = false;
  SetLevel(unsigned(level));
  return true;
}

void
SkySightClient::ResumeAutoLevel() noexcept
{
  if (active_layer == nullptr || !active_layer->HasLevels())
    return;

  active_layer->level_auto = true;
  UpdateAutoLevel();
}

void
SkySightClient::UpdateAutoLevel() noexcept
{
  if (active_layer != nullptr && active_layer->HasLevels())
    SetLevel(GetWantedLevel(*active_layer));
}

void
SkySightClient::DeactivateLayer()
{
  api->CancelTileDownloads();
  planned_neighbours.clear();
  (void)api->SetNeighbourTiles(planned_neighbours);
  active_layer = nullptr;
  manual_update_requested = false;
  ResetTiles();
  OnDataUpdated();
}

void
SkySightClient::OnDataUpdated() noexcept
{
  /* plan the tiles on the map again */
  planned_tiles.clear();
  neighbours_planned = false;

  if (auto *map = UIGlobals::GetMapIfActive())
    map->DeferRedraw();

  if (CommonInterface::main_window != nullptr)
    CommonInterface::main_window->SendCalculatedUpdate();
}

void
SkySightClient::OnForecastThrottled() noexcept
{
  if (throttle_notification_active)
    return;

  throttle_notification_active = true;
  StaticString<128> message;
  message.Format(_("SkySight rate limit reached; continuing in %u seconds."),
                 unsigned(GetThrottleRemainingSeconds()));
  Message::AddMessage(message.c_str());
}

void
SkySightClient::OnAccountStatusChanged() noexcept
{
  /* say it once: nothing is asked of the server again until the
     pilot has connected again or the subscription is back */
  const auto message = GetStatusMessage();
  if (!message.empty() && message != notified_status.c_str())
    Message::AddMessage(message.c_str());

  notified_status = message;
  OnDataUpdated();
}

void
SkySightClient::OnForecastResumed() noexcept
{
  if (!throttle_notification_active)
    return;

  throttle_notification_active = false;
  Message::AddMessage(_("SkySight downloads resumed."));
}

void
SkySightClient::OnPreloadProgress(
  const SkySight::PreloadProgress &progress) noexcept
{
  StaticString<128> text;
  if (progress.total == 0)
    text = _("Loading SkySight forecast steps...");
  else
    text.Format(_("SkySight forecasts: %u of %u available..."),
                progress.GetReady(), progress.cached + progress.total);

  auto &bar = BackgroundDownloadProgress::Get();
  if (preload_progress_visible)
    bar.SetText(text.c_str());
  else {
    bar.Begin(text.c_str());
    preload_progress_visible = true;
  }

  bar.SetProgressRange(std::max(1u, progress.total));
  bar.SetProgressPosition(std::min(progress.completed, progress.total));
}

void
SkySightClient::OnPreloadCancelled() noexcept
{
  if (!preload_progress_visible)
    return;

  BackgroundDownloadProgress::Get().End();
  preload_progress_visible = false;
}

void
SkySightClient::OnPreloadFinished(
  const SkySight::PreloadProgress &progress) noexcept
{
  OnPreloadCancelled();

  StaticString<160> summary;
  if (progress.IsComplete())
    summary.Format(_("SkySight offline cache ready: %u files."),
                   progress.GetReady());
  else
    /* the files that were left for another preload are among those
       that are not ready, and have not failed */
    summary.Format(_("SkySight cache finished: "
                     "%u of %u files ready, %u failed."),
                   progress.GetReady(), progress.GetWanted(),
                   progress.failed);

  Message::AddMessage(summary.c_str());
  OnDataUpdated();
}

void
SkySightClient::OnPreloadFailed() noexcept
{
  OnPreloadCancelled();
  Message::AddMessage(_("Couldn't preload forecast data."));
}

bool
SkySightClient::UpdateActiveLayer(unsigned index, Path path,
                                  const GeoBitmap::TileData &tile,
                                  time_t time)
{
#ifndef ENABLE_OPENGL
  (void)index;
  (void)path;
  (void)tile;
  (void)time;
  return false;
#else
  if (active_layer == nullptr)
    return false;

  auto *map = UIGlobals::GetMap();
  if (map == nullptr)
    return false;

  StaticString<160> label;
  label.Format("SkySight: %s", active_layer->name.c_str());
  if (active_layer->HasLevels())
    label.AppendFormat(" %s", FormatUserAltitude(
      active_layer->levels[active_layer->level].altitude).c_str());

  if (active_layer->SupportsLiveTiles())
    label.AppendFormat(" (%u/%u/%u)", tile.zoom, tile.x, tile.y);
  else
    label.AppendFormat(" (%s)",
                       SkySight::FormatForecastTimeLabel(
                         *active_layer, time,
                         GetForecastDisplayOffset()).c_str());

  try {
    Bitmap bitmap;
    if (!bitmap.LoadFile(path)) {
      api->DiscardUnreadableTile(path);
      return false;
    }

    /* the place of a tile follows from its number; the image itself
       carries no georeference */
    auto overlay = std::make_unique<MapOverlayBitmap>(
      std::move(bitmap), GeoBitmap::GetGeoQuadrilateral(tile),
      label.c_str());
    overlay->SetAlpha(active_layer->alpha);
    map->SetOverlay(index, std::move(overlay));
    return true;
  } catch (...) {
    return false;
  }
#endif
}

void
SkySightClient::UpdateNeighbourTiles(
  [[maybe_unused]] const MapWindowProjection &projection,
  [[maybe_unused]] const GeoBounds &map_bounds) noexcept
{
#ifdef ENABLE_OPENGL
  std::vector<SkySight::ForecastTile> tiles;

  try {
    if (active_layer != nullptr && IsAutoUpdateEnabled()) {
      /* the tiles on the screen and no others, by zoom level;
         forecast layers usually have the same ones */
      std::map<unsigned, std::vector<GeoBitmap::TileData>> visible;
      const auto add = [&](const SkySight::Layer &layer, unsigned level,
                           const SkySight::ForecastFrame &frame) {
        const unsigned zoom = GeoBitmap::GetTile(
          projection, layer.zoom_min, layer.zoom_max).zoom;
        const auto [i, inserted] = visible.try_emplace(zoom);
        if (inserted)
          i->second = CollectVisibleTiles(
            map_bounds, GeoBitmap::GetTile(map_bounds, zoom),
            GeoBounds::Invalid(), TILE_RANGE_OFFSET);

        for (const auto &tile : i->second)
          tiles.push_back({&layer, level, frame, tile});
      };

      const auto &layer = *active_layer;
      if (const auto *frame = layer.SupportsLiveTiles()
            ? nullptr
            : layer.FindFrame(layer.forecast_time);
          frame != nullptr) {
        /* where the arrows of the time row lead */
        for (const auto &i :
               SkySight::GetAdjacentForecastFrames(layer, frame->time))
          add(layer, layer.level, i);
      }

      /* where the arrows of the layer row lead; see
         SkySight::StepLayer() */
      const int count = int(api->NumSelectedLayers());
      int current = 0;
      for (int i = 0; i < count; ++i)
        if (api->GetSelectedLayer(std::size_t(i)) == active_layer) {
          current = i;
          break;
        }

      const auto now = std::time(nullptr);
      const auto utc_offset = GetForecastDisplayOffset();
      const SkySight::Layer *seen = nullptr;
      for (const int delta : {-1, 1}) {
        const auto *other = count > 0
          ? api->GetSelectedLayer(std::size_t((current + delta + count) %
                                              count))
          : nullptr;

        /* an observation is out of date before the pilot gets to
           it */
        if (other == nullptr || other == active_layer || other == seen ||
            other->SupportsLiveTiles())
          continue;

        seen = other;

        /* the step ApplyPageOverlay() would choose */
        const time_t time = page_time > 0
          ? SkySight::GetForecastStepTime(*other, page_time, utc_offset)
          : SkySight::ChooseAutomaticForecastTime(*other, now, utc_offset);
        if (const auto *frame = other->FindFrame(time); frame != nullptr)
          add(*other, other->HasLevels() ? GetWantedLevel(*other) : 0,
              *frame);
      }
    }
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight neighbour tile planning failed");
    return;
  }

  if (neighbours_planned && tiles == planned_neighbours)
    return;

  planned_neighbours = std::move(tiles);
  neighbours_planned = true;

  if (const unsigned added = api->SetNeighbourTiles(planned_neighbours);
      added > 0)
    LogFmt("SkySight tiles: fetching {} tiles next to '{}'", added,
           active_layer->GetTileLayerId());
#endif
}

bool
SkySightClient::DisplayTileLayer()
{
#ifndef ENABLE_OPENGL
  return false;
#else
  auto *map_window = UIGlobals::GetMapIfActive();
  if (map_window == nullptr || active_layer == nullptr)
    return false;

  const auto &projection = map_window->VisibleProjection();
  const auto map_bounds = projection.GetScreenBounds();
  if (!map_bounds.Check() || !map_bounds.IsValid())
    return false;

  if (displayed_layer != active_layer) {
    ResetTiles();
    displayed_layer = active_layer;
  }

  const auto &layer = *active_layer;

  /* Which picture to show: the newest observation or the chosen
     forecast step.  An observation that is ten minutes older may
     stand in while the newest is loading; another forecast step may
     not, because it shows another time of day. */
  time_t refresh_time = 0, updated = 0;
  time_t interval = SkySight::LIVE_TILE_INTERVAL_SECONDS;
  unsigned fallback_steps = 1;
  unsigned zoom;
  GeoBounds coverage = GeoBounds::Invalid();

  if (layer.SupportsLiveTiles()) {
    refresh_time = layer.last_update;
    interval = layer.live_interval;
    fallback_steps = SkySight::RECENT_LIVE_TILE_FALLBACK_STEPS;
    coverage = layer.live_bounds;

    const auto map_tile = GeoBitmap::GetTile(
      projection, layer.zoom_min,
      SkySight::GetLiveTileMapZoomMaximum(layer.zoom_max));
    zoom = SkySight::SelectLiveTileZoom(map_tile.zoom, layer.zoom_min);
  } else {
    if (const auto *frame = layer.FindFrame(layer.forecast_time);
        frame != nullptr) {
      refresh_time = frame->time;
      updated = frame->updated;
    }

    zoom = GeoBitmap::GetTile(projection, layer.zoom_min,
                              layer.zoom_max).zoom;
  }

  if (refresh_time <= 0) {
    /* nothing is published for this time or this place */
    for (unsigned i = 0; i < tile_filenames.size(); ++i) {
      if (tile_filenames[i].empty())
        continue;

      map_window->SetOverlay(i, nullptr);
      tile_filenames[i].clear();
      tile_coordinates[i] = {};
      tile_timestamps[i] = 0;
    }

    planned_tiles.clear();
    api->ReconcileTileDownloads({});
    UpdateNeighbourTiles(projection, map_bounds);
    return false;
  }

  const auto base_tile = GeoBitmap::GetTile(map_bounds, zoom);
  const auto visible_tiles = CollectVisibleTiles(
    map_bounds, base_tile, coverage, TILE_RANGE_OFFSET);

  if (!planned_tiles.empty() &&
      planned_time == refresh_time &&
      planned_updated == updated &&
      IsSameBounds(planned_bounds, map_bounds) &&
      IsSameTileSequence(planned_tiles, visible_tiles)) {
    return !visible_tiles.empty();
  }

  planned_time = refresh_time;
  planned_updated = updated;
  planned_bounds = map_bounds;
  planned_tiles = visible_tiles;

  TileCacheIndex cache{*api, layer, updated};
  std::vector<TargetTile> target_tiles;
  target_tiles.reserve(visible_tiles.size());
  for (const auto &visible : visible_tiles) {
    target_tiles.push_back({
      visible,
      cache.Find(visible, refresh_time).exists,
    });
  }

  std::array<unsigned, SkySight::RECENT_LIVE_TILE_FALLBACK_STEPS>
    timestamp_coverage{};
  for (unsigned step = 0; step < fallback_steps; ++step) {
    const auto candidate_time = refresh_time - time_t(step) * interval;

    for (const auto &target : target_tiles) {
      bool covered = cache.Find(target.tile, candidate_time).CanShow();
      for (unsigned ancestor_zoom = target.tile.zoom;
           !covered && ancestor_zoom > layer.zoom_min;) {
        --ancestor_zoom;
        covered = cache.Find(
          SkySight::GetTileAncestor(target.tile, ancestor_zoom),
          candidate_time).CanShow();
      }

      if (covered)
        ++timestamp_coverage[step];
    }

    for (std::size_t i = 0; i < tile_filenames.size(); ++i)
      if (!tile_filenames[i].empty() &&
          tile_coordinates[i].zoom > zoom &&
          tile_timestamps[i] == candidate_time &&
          GeoBitmap::GetBounds(tile_coordinates[i]).Overlaps(map_bounds))
        ++timestamp_coverage[step];
  }

  const time_t display_timestamp =
    SkySight::SelectCoherentLiveTileTimestamp(refresh_time,
                                               timestamp_coverage,
                                               interval);

  std::vector<DisplayTile> fallback_tiles;
  std::vector<DisplayTile> target_zoom_tiles;
  fallback_tiles.reserve(target_tiles.size());
  target_zoom_tiles.reserve(target_tiles.size());

  if (display_timestamp > 0) {
    for (const auto &target : target_tiles) {
      const auto &cached_target = cache.Find(target.tile, display_timestamp);
      if (cached_target.CanShow()) {
        /* a tile without data is known, and shows nothing */
        if (!cached_target.empty)
          AppendUniqueTile(target_zoom_tiles,
                           {target.tile, cached_target.timestamp,
                            cached_target.GetShownPath().c_str()});
        continue;
      }

      for (unsigned ancestor_zoom = target.tile.zoom;
           ancestor_zoom > layer.zoom_min;) {
        --ancestor_zoom;
        const auto ancestor =
          SkySight::GetTileAncestor(target.tile, ancestor_zoom);
        const auto &cached = cache.Find(ancestor, display_timestamp);
        if (!cached.CanShow())
          continue;

        if (!cached.empty)
          AppendUniqueTile(fallback_tiles,
                           {ancestor, cached.timestamp,
                            cached.GetShownPath().c_str()});
        break;
      }
    }
  }

  std::vector<DisplayTile> display_tiles;
  display_tiles.reserve(fallback_tiles.size() + target_zoom_tiles.size());
  display_tiles.insert(display_tiles.end(), fallback_tiles.begin(),
                       fallback_tiles.end());
  display_tiles.insert(display_tiles.end(), target_zoom_tiles.begin(),
                       target_zoom_tiles.end());

  const bool target_view_complete = !target_tiles.empty() &&
    std::all_of(target_tiles.begin(), target_tiles.end(),
                [](const auto &target) {
                  return target.exact_refresh_available;
                });
  if (!target_view_complete && display_timestamp > 0) {
    /* When zooming out, already displayed children cannot be discovered by
       walking the new target's ancestors.  Keep visible children until the
       coarser target view has arrived. */
    for (std::size_t i = 0; i < tile_filenames.size(); ++i) {
      const auto &tile = tile_coordinates[i];
      if (tile_filenames[i].empty() || tile.zoom <= zoom ||
          tile_timestamps[i] != display_timestamp ||
          !GeoBitmap::GetBounds(tile).Overlaps(map_bounds))
        continue;

      AppendUniqueTile(display_tiles,
                       {tile, tile_timestamps[i], tile_filenames[i]});
    }
  }

  unsigned slot = 0;
  for (const auto &display : display_tiles) {
    if (slot >= tile_filenames.size())
      break;

    if (tile_filenames[slot] != display.path) {
      if (UpdateActiveLayer(slot, Path{display.path.c_str()}, display.tile,
                            display.timestamp)) {
        tile_filenames[slot] = display.path;
        tile_coordinates[slot] = display.tile;
        tile_timestamps[slot] = display.timestamp;
      } else if (!tile_filenames[slot].empty()) {
        /* what this slot shows belongs to another place or to
           another forecast step */
        map_window->SetOverlay(slot, nullptr);
        tile_filenames[slot].clear();
        tile_coordinates[slot] = {};
        tile_timestamps[slot] = 0;
      }
    } else {
      tile_coordinates[slot] = display.tile;
      tile_timestamps[slot] = display.timestamp;
    }
    ++slot;
  }

  while (slot < tile_filenames.size()) {
    if (!tile_filenames[slot].empty()) {
      map_window->SetOverlay(slot, nullptr);
      tile_filenames[slot].clear();
    }
    tile_coordinates[slot] = {};
    tile_timestamps[slot] = 0;
    ++slot;
  }

  std::set<std::string, std::less<>> desired_keys;
  std::vector<GeoBitmap::TileData> missing_target_tiles;
  missing_target_tiles.reserve(target_tiles.size());

  if (IsDownloadAllowed()) {
    for (const auto &target : target_tiles) {
      const auto &exact = cache.Find(target.tile, refresh_time);
      desired_keys.emplace(exact.path.c_str());
      if (!target.exact_refresh_available)
        missing_target_tiles.push_back(target.tile);
    }
  }

  const auto missing_count = unsigned(missing_target_tiles.size());
  if (missing_count > logged_tile_count) {
    LogFmt("SkySight tiles: requesting {} tiles for '{}'", missing_count,
           layer.GetTileLayerId());
    logged_tile_count = missing_count;
  } else if (missing_count == 0 && target_view_complete &&
             logged_tile_count > 0) {
    LogFmt("SkySight tiles: update complete for '{}'",
           layer.GetTileLayerId());
    logged_tile_count = 0;
  }

  /* this cancels the downloads of the step the pilot has just left,
     although UpdateNeighbourTiles() asks for them again: the
     connections go to what is on the map now */
  api->ReconcileTileDownloads(desired_keys);
  for (const auto &tile : missing_target_tiles)
    api->EnsureTile(layer, refresh_time, updated, tile);

  UpdateNeighbourTiles(projection, map_bounds);

  if (manual_update_requested && target_view_complete)
    manual_update_requested = false;

  return !visible_tiles.empty();
#endif
}

void
SkySightClient::Render()
{
#ifndef ENABLE_OPENGL
  return;
#else
  assert(InMainThread());

  if (active_layer == nullptr)
    return;

  (void)DisplayTileLayer();
#endif
}
