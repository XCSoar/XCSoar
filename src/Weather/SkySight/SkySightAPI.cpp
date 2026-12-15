// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SkySightAPI.hpp"
#include "ForecastUtils.hpp"
#include "SkySightCache.hpp"
#include "SkySightRequest.hpp"
#include "SkySightClient.hpp"
#include "Tiles.hpp"
#include "io/FileReader.hxx"
#include "io/FileOutputStream.hxx"
#include "json/Parse.hxx"
#include "json/Serialize.hxx"
#include "lib/fmt/PathFormatter.hpp"
#include "lib/fmt/ToBuffer.hxx"
#include "time/BrokenDateTime.hpp"
#include "Language/Language.hpp"
#include "LogFile.hpp"
#include "system/FileUtil.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

namespace {

constexpr time_t LAYERS_RETRY_SECONDS = 30;
constexpr time_t CATALOG_CACHE_MAX_AGE = 12 * 60 * 60;

/** Do not ask for the forecast steps more often than this. */
constexpr time_t AVAILABILITY_MIN_SECONDS = 10;

/** Ask again this long after nothing could be loaded. */
constexpr time_t AVAILABILITY_RETRY_SECONDS = 30;

/**
 * Forecasts are published a few times a day, but an update should
 * not take long to show up while its layer is on the map.
 */
constexpr time_t AVAILABILITY_REFRESH_SECONDS = 5 * 60;

/** Give up on a round after this many failed requests. */
constexpr unsigned AVAILABILITY_MAX_FAILURES = 3;

/**
 * The most tiles one preload is for.  A pilot who asks for more gets
 * a smaller area, see SkySight::ChoosePreloadSide().
 */
constexpr std::size_t MAX_PRELOAD_TILES = 5000;

/**
 * How long a preload waits for the forecast steps.  The request for
 * them gives up after #AVAILABILITY_MAX_FAILURES attempts, but it may
 * never get as far as an attempt: an access token that has expired
 * cannot be renewed without a network.
 */
constexpr time_t PRELOAD_STEPS_TIMEOUT = 120;

/** Satellites and radars publish every five to fifteen minutes. */
constexpr time_t OBSERVATION_POLL_SECONDS = 2 * 60;
constexpr time_t OBSERVATION_RETRY_SECONDS = 30;

[[nodiscard]] bool
MetadataCacheFresh(time_t last_refresh, time_t now) noexcept
{
  return last_refresh != 0 && now < last_refresh + CATALOG_CACHE_MAX_AGE;
}

time_t
GetMetadataCacheTime(Path path) noexcept
{
  const auto modification = File::GetLastModification(path);
  return modification == std::chrono::system_clock::time_point{}
    ? 0
    : std::chrono::system_clock::to_time_t(modification);
}

bool
LoadMetadataCache(Path path, boost::json::value &value) noexcept
{
  try {
    FileReader reader(path);
    value = Json::Parse(reader);
    return true;
  } catch (...) {
    return false;
  }
}

/**
 * The list of forecast steps depends on which models cover a place,
 * not on the exact place.  Asking for a coarse grid point keeps a
 * moving map from asking again all the time.
 */
[[nodiscard]] GeoPoint
SnapLocation(GeoPoint location) noexcept
{
  if (!location.IsValid())
    return GeoPoint::Invalid();

  constexpr double GRID = 0.5;
  const auto snap = [](double degrees) noexcept {
    return std::round(degrees / GRID) * GRID;
  };

  return {
    Angle::Degrees(snap(location.longitude.AsDelta().Degrees())),
    Angle::Degrees(std::clamp(snap(location.latitude.Degrees()),
                              -90., 90.)),
  };
}

[[nodiscard]] bool
IsSameLocation(const GeoPoint &a, const GeoPoint &b) noexcept
{
  return a.IsValid() == b.IsValid() &&
    (!a.IsValid() ||
     (a.longitude == b.longitude && a.latitude == b.latitude));
}

/**
 * The UTC days (each as its 00:00) that hold the pilot's today and
 * tomorrow, the one that holds @p now first.  The server lists the
 * steps of one UTC day at a time, and a soaring day in Australia or
 * America spans two of them.
 */
[[nodiscard]] std::vector<time_t>
GetAvailabilityDays(time_t now, RoughTimeDelta utc_offset)
{
  using SkySight::SECONDS_PER_DAY;

  const time_t begin =
    SkySight::GetLocalForecastDay(now, utc_offset) - utc_offset.AsSeconds();
  const time_t end = begin + 2 * SECONDS_PER_DAY;
  const time_t today = now / SECONDS_PER_DAY * SECONDS_PER_DAY;

  std::vector<time_t> days{today};
  for (time_t day = begin / SECONDS_PER_DAY * SECONDS_PER_DAY; day < end;
       day += SECONDS_PER_DAY)
    if (day != today)
      days.push_back(day);

  return days;
}

} // namespace

SkySightAPI::SkySightAPI(SkySightClient &_owner, CurlGlobal &curl, Path _cache_path)
  :owner(_owner),
   request(std::make_unique<SkySightRequest>(*this, curl, _cache_path)),
   cache_path(_cache_path)
{
  InitialiseLayers(layers);
}

SkySightAPI::~SkySightAPI()
{
  BeginShutdown();
}

void
SkySightAPI::BeginShutdown() noexcept
{
  if (shutting_down)
    return;

  shutting_down = true;
  if (request != nullptr)
    request->BeginShutdown();
}

AllocatedPath
SkySightAPI::GetLayersCachePath() const noexcept
{
  return AllocatedPath::Build(cache_path,
                              SkySightCache::LAYERS_CACHE_FILENAME);
}

AllocatedPath
SkySightAPI::GetAvailabilityCachePath(time_t day) const noexcept
{
  const auto date = BrokenDateTime::FromUnixTime(day);
  const auto filename = FmtBuffer<64>(
    "{}{:04}{:02}{:02}{}", SkySightCache::AVAILABILITY_CACHE_PREFIX,
    date.year, date.month, date.day,
    SkySightCache::AVAILABILITY_CACHE_SUFFIX);
  return AllocatedPath::Build(cache_path, filename.c_str());
}

void
SkySightAPI::LoadCachedLayers() noexcept
{
  boost::json::value value;
  const auto path = GetLayersCachePath();
  if (!LoadMetadataCache(path, value) ||
      !ParseLayers(value, "SkySight cached layers parsing failed"))
    return;

  last_layers_refresh = GetMetadataCacheTime(path);
}

void
SkySightAPI::LoadCachedAvailability() noexcept
{
  /* what the last session knew lets a flight without a network find
     the tiles it has preloaded */
  try {
    for (const time_t day :
           GetAvailabilityDays(std::time(nullptr),
                               owner.GetForecastDisplayOffset())) {
      boost::json::value value;
      if (!LoadMetadataCache(GetAvailabilityCachePath(day), value))
        continue;

      try {
        availability[day] = SkySight::ParseAvailability(value);
        availability_loaded = true;
      } catch (...) {
      }
    }

    RebuildFrames();
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight cached forecast steps could not be loaded");
  }
}

void
SkySightAPI::StoreMetadataCache(Path path,
                                const boost::json::value &value) const noexcept
{
  try {
    Directory::Create(cache_path);
    FileOutputStream file(path);
    Json::Serialize(file, value);
    file.Commit();
  } catch (...) {
    LogError(std::current_exception(), "SkySight metadata cache write failed");
  }
}

bool
SkySightAPI::ParseLayers(const boost::json::value &value,
                         const char *error_context) noexcept
{
  try {
    auto catalogue = SkySight::ParseLayers(value);
    if (catalogue.empty())
      return false;

    /* the pilot flies at one altitude and wants to see that one */
    SkySight::FoldLevelLayers(catalogue, "wave",
                              C_("Weather layer", "Wave"));

    std::vector<SkySight::Layer> new_layers;
    InitialiseLayers(new_layers);
    new_layers.reserve(new_layers.size() + catalogue.size());
    for (auto &layer : catalogue)
      if (std::none_of(new_layers.begin(), new_layers.end(),
                       [&layer](const auto &other) {
                         return other.id == layer.id;
                       }))
        new_layers.push_back(std::move(layer));

    for (auto &layer : new_layers)
      if (const auto *existing = GetLayer(layer.id); existing != nullptr)
        layer.CopyRuntimeStateFrom(*existing);

    layers = std::move(new_layers);
    layers_loaded = true;
    return true;
  } catch (...) {
    LogError(std::current_exception(), error_context);
    return false;
  }
}

void
SkySightAPI::InitialiseLayers(std::vector<SkySight::Layer> &new_layers)
{
  new_layers.clear();

  /* these two are not in the catalogue: they are observations, with
     tile URLs of their own (see SkySight::GetTileKind()) */
  new_layers.emplace_back("satellite", C_("Weather layer", "Satellite"),
                          _("Live SkySight satellite tiles"),
                          true, 1, 8, 1.0f);

  new_layers.emplace_back("rain", C_("Weather layer", "Rain"),
                          _("Live SkySight precipitation tiles"),
                          true, 1, 8, 0.7f);
}

void
SkySightAPI::Configure()
{
  if (shutting_down)
    return;

  CancelPreload();

  layers_loaded = false;
  last_layers_request = 0;
  last_layers_refresh = 0;
  availability.clear();
  availability_queue.clear();
  availability_location = GeoPoint::Invalid();
  last_availability_request = 0;
  availability_failures = 0;
  availability_loaded = false;
  availability_refresh_requested = false;
  observation_sources.clear();
  last_observation_request = 0;
  observations_loaded = false;
  InitialiseLayers(layers);
  selected_layer_ids.clear();

  request->Configure();
  if (!request->IsConnected())
    /* the cache belongs to the account that filled it */
    return;

  LoadCachedLayers();
  LoadCachedAvailability();
}

bool
SkySightAPI::IsConnected() const noexcept
{
  return request->IsConnected();
}

bool
SkySightAPI::NeedsReconnect() const noexcept
{
  return request->NeedsReconnect();
}

const SkySight::AccountStatus &
SkySightAPI::GetAccountStatus() const noexcept
{
  return request->GetAccountStatus();
}

void
SkySightAPI::RequestAccountStatus() noexcept
{
  request->RequestAccountStatus();
}

bool
SkySightAPI::IsThrottled() const noexcept
{
  return request->IsThrottled();
}

time_t
SkySightAPI::GetThrottleRemainingSeconds() const noexcept
{
  return request->GetThrottleRemainingSeconds();
}

time_t
SkySightAPI::GetAvailabilityRetryRemainingSeconds() const noexcept
{
  return availability_queue.empty()
    ? 0
    : request->GetAvailabilityRetryRemainingSeconds();
}

void
SkySightAPI::Poll() noexcept
{
  if (shutting_down)
    return;

  if (request->Poll())
    OnThrottleEnded();

  PollLayers();
  PollAvailability();
  PollObservations();

  if ((preload_phase == PreloadPhase::WAITING ||
       preload_phase == PreloadPhase::STEPS) &&
      std::time(nullptr) >= preload_started + PRELOAD_STEPS_TIMEOUT)
    FailPreload();

  if (UpdateAutomaticForecastTimes())
    owner.OnDataUpdated();

  UpdatePendingDownloads();
}

std::size_t
SkySightAPI::NumLayers() const noexcept
{
  return layers.size();
}

const SkySight::Layer *
SkySightAPI::GetLayer(std::size_t index) const noexcept
{
  return index < layers.size()
    ? &layers[index]
    : nullptr;
}

SkySight::Layer *
SkySightAPI::GetLayer(std::string_view id) noexcept
{
  for (auto &i : layers)
    if (i == id)
      return &i;

  return nullptr;
}

const SkySight::Layer *
SkySightAPI::GetLayer(std::string_view id) const noexcept
{
  for (const auto &layer : layers)
    if (layer == id)
      return &layer;

  return nullptr;
}

const SkySight::Layer *
SkySightAPI::GetSelectedLayer(std::size_t index) const noexcept
{
  return index < selected_layer_ids.size()
    ? GetLayer(selected_layer_ids[index])
    : nullptr;
}

const SkySight::Layer *
SkySightAPI::GetSelectedLayer(std::string_view id) const noexcept
{
  return IsSelectedLayer(id) ? GetLayer(id) : nullptr;
}

SkySight::Layer *
SkySightAPI::GetSelectedLayer(std::string_view id) noexcept
{
  return IsSelectedLayer(id) ? GetLayer(id) : nullptr;
}

bool
SkySightAPI::IsSelectedLayer(std::string_view id) const noexcept
{
  return std::find(selected_layer_ids.begin(), selected_layer_ids.end(), id) !=
    selected_layer_ids.end();
}

bool
SkySightAPI::SelectedLayersFull() const noexcept
{
  return selected_layer_ids.size() >= MAX_SELECTED_LAYERS;
}

bool
SkySightAPI::AddSelectedLayer(std::string_view id)
{
  if (SelectedLayersFull() || IsSelectedLayer(id) || GetLayer(id) == nullptr)
    return false;

  selected_layer_ids.emplace_back(id);
  return true;
}

bool
SkySightAPI::RemoveSelectedLayer(std::string_view id) noexcept
{
  const auto i = std::find(selected_layer_ids.begin(), selected_layer_ids.end(), id);
  if (i == selected_layer_ids.end())
    return false;

  selected_layer_ids.erase(i);
  return true;
}

void
SkySightAPI::ClearSelectedLayers() noexcept
{
  selected_layer_ids.clear();
}

bool
SkySightAPI::HasSelectedForecastLayer() const noexcept
{
  return std::any_of(selected_layer_ids.begin(), selected_layer_ids.end(),
                     [this](const auto &id) {
                       const auto *layer = GetLayer(id);
                       return layer != nullptr &&
                         !layer->SupportsLiveTiles();
                     });
}

AllocatedPath
SkySightAPI::GetTilePath(const SkySight::Layer &layer, unsigned level,
                         time_t time, time_t updated,
                         const GeoBitmap::TileData &tile) const
{
  const auto filename = SkySight::MakeTileFileName(
    SkySight::GetTileKind(layer), layer.GetTileLayerId(level),
    layer.GetTileRevision(level), time, updated, tile);
  return AllocatedPath::Build(cache_path, filename.c_str());
}

AllocatedPath
SkySightAPI::FindSupersededTile(const SkySight::Layer &layer, time_t time,
                                time_t updated,
                                const GeoBitmap::TileData &tile) noexcept
{
  if (updated <= 0)
    /* an observation is published once */
    return nullptr;

  try {
    const auto layer_id = layer.GetTileLayerId();
    const unsigned revision = layer.GetTileRevision(layer.level);

    auto &found = superseded_tiles;
    if (found.layer_id != layer_id || found.revision != revision ||
        found.time != time || found.updated != updated)
      found = {
        std::string{layer_id}, revision, time, updated,
        SkySightCache::FindSupersededTiles(cache_path,
                                           SkySight::GetTileKind(layer),
                                           layer_id, revision,
                                           time, updated),
      };

    const auto i = found.publications.find(
      SkySightCache::TileKey{tile.zoom, tile.x, tile.y});
    if (i == found.publications.end())
      return nullptr;

    /* the file may have been deleted since the cache was listed */
    auto path = GetTilePath(layer, time, i->second, tile);
    if (File::Exists(path))
      return path;
  } catch (...) {
  }

  return nullptr;
}

void
SkySightAPI::DiscardUnreadableTile(Path path) noexcept
{
  if (!File::Exists(path) || SkySightCache::IsTileImage(path))
    return;

  /* a download is checked in the same way, so the file was damaged
     on this device, and what is downloaded in its place will not be
     deleted again */
  LogFmt("SkySight: tile '{}' is damaged, fetching it again",
         path.GetBase());
  File::Delete(path);

  /* it may be one of these */
  superseded_tiles = {};
}

void
SkySightAPI::EnsureTile(const SkySight::Layer &layer, time_t time,
                        time_t updated,
                        const GeoBitmap::TileData &tile) noexcept
{
  try {
    request->DownloadTile({
      GetTilePath(layer, time, updated, tile),
      SkySight::GetTileKind(layer),
      std::string{layer.GetTileLayerId()},
      time,
      tile,
    }, SkySightRequest::TilePurpose::VIEW);
  } catch (...) {
    LogError(std::current_exception(), "SkySight tile queueing failed");
  }
}

void
SkySightAPI::CancelTileDownloads() noexcept
{
  request->CancelTileDownloads();
}

unsigned
SkySightAPI::SetNeighbourTiles(
  const std::vector<SkySight::ForecastTile> &tiles) noexcept
{
  unsigned added = 0;

  try {
    std::set<std::string, std::less<>> keys;
    for (const auto &i : tiles) {
      auto path = GetTilePath(*i.layer, i.level, i.frame.time,
                              i.frame.updated, i.tile);
      keys.emplace(path.c_str());
      if (File::Exists(path))
        continue;

      if (request->DownloadTile({
            std::move(path),
            SkySight::GetTileKind(*i.layer),
            std::string{i.layer->GetTileLayerId(i.level)},
            i.frame.time,
            i.tile,
          }, SkySightRequest::TilePurpose::NEIGHBOUR) ==
          SkySightRequest::TileResult::QUEUED)
        ++added;
    }

    request->ReconcileNeighbourTiles(keys);
  } catch (...) {
    LogError(std::current_exception(), "SkySight tile queueing failed");
  }

  return added;
}

SkySightCache::Usage
SkySightAPI::ClearDownloadedData() noexcept
{
  CancelPreload();
  request->CancelTileDownloads();
  request->ReconcileNeighbourTiles({});
  UpdatePendingDownloads();
  superseded_tiles = {};
  return SkySightCache::ClearDownloadedData(cache_path);
}

std::set<std::string, std::less<>>
SkySightAPI::GetPreloadLayers(std::string_view layer_id) const
{
  std::set<std::string, std::less<>> result;
  for (const auto &id : selected_layer_ids) {
    const auto *layer = GetLayer(id);
    if (layer != nullptr && !layer->SupportsLiveTiles() &&
        (layer_id.empty() || id == layer_id))
      result.insert(id);
  }

  return result;
}

std::vector<SkySight::ForecastTile>
SkySightAPI::PlanPreload(
  const std::set<std::string, std::less<>> &layer_ids,
  GeoPoint location, unsigned &cached, unsigned &left_out,
  unsigned &side_km) const
{
  cached = 0;
  left_out = 0;
  side_km = SkySight::PRELOAD_SIDE_KM;
  std::vector<SkySight::ForecastTile> plan;

  if (!location.IsValid())
    return plan;

  const auto now = std::time(nullptr);
  const auto utc_offset = owner.GetForecastDisplayOffset();

  struct Step {
    const SkySight::Layer *layer;
    unsigned level;
    SkySight::ForecastFrame frame;
  };

  std::vector<Step> steps;
  for (const auto &id : layer_ids) {
    const auto *layer = GetLayer(id);
    if (layer == nullptr || layer->SupportsLiveTiles())
      continue;

    /* all levels: the pilot will climb through them, and the map
       follows */
    const unsigned n_levels = std::max<std::size_t>(layer->levels.size(), 1);
    for (const auto &frame :
           SkySight::GetForecastPreloadFrames(*layer, now, utc_offset))
      for (unsigned level = 0; level < n_levels; ++level)
        steps.push_back({layer, level, frame});
  }

  /* If all of this is too much, the pilot gets all the layers and
     forecast steps for a smaller area.  The tiles that are in the
     cache count as well, or the area would grow again as the cache
     fills. */
  side_km = SkySight::ChoosePreloadSide([&](unsigned _side_km) {
    std::size_t n = 0;
    for (const auto &step : steps)
      n += SkySight::GetPreloadTiles(location, step.layer->zoom_min,
                                     step.layer->zoom_max,
                                     _side_km).size();
    return n;
  }, MAX_PRELOAD_TILES);

  /* if not even the smallest area fits, all layers lose their
     latest steps rather than some layers all of theirs */
  std::stable_sort(steps.begin(), steps.end(),
                   [](const Step &a, const Step &b) noexcept {
                     return a.frame.time < b.frame.time;
                   });

  for (const auto &step : steps) {
    const auto &layer = *step.layer;
    for (const auto &tile :
           SkySight::GetPreloadTiles(location, layer.zoom_min,
                                     layer.zoom_max, side_km)) {
      if (File::Exists(GetTilePath(layer, step.level, step.frame.time,
                                   step.frame.updated, tile))) {
        ++cached;
        continue;
      }

      if (plan.size() >= MAX_PRELOAD_TILES) {
        /* the pilot is told, and another preload fetches these */
        ++left_out;
        continue;
      }

      plan.push_back({&layer, step.level, step.frame, tile});
    }
  }

  return plan;
}

unsigned
SkySightAPI::CountPreloadTiles(std::string_view layer_id) const noexcept
{
  try {
    unsigned cached, left_out, side_km;
    return PlanPreload(GetPreloadLayers(layer_id),
                       owner.GetForecastLocation(), cached,
                       left_out, side_km).size();
  } catch (...) {
    return 0;
  }
}

bool
SkySightAPI::StartPreload(std::string_view layer_id) noexcept
{
  const auto location = owner.GetForecastLocation();
  if (shutting_down || !IsConnected() || NeedsReconnect() ||
      !location.IsValid())
    return false;

  try {
    auto ids = GetPreloadLayers(layer_id);
    if (ids.empty())
      return false;

    preload_layers.merge(std::move(ids));
  } catch (...) {
    return false;
  }

  switch (preload_phase) {
  case PreloadPhase::IDLE:
    /* the pilot has asked for this place; the map may be elsewhere
       by the time the forecast steps are here */
    preload_location = location;
    preload_started = std::time(nullptr);

    /* a forecast that was published a minute ago has other tiles
       than the one this client knows: ask first */
    if (availability_queue.empty()) {
      preload_phase = PreloadPhase::WAITING;
      availability_refresh_requested = true;
    } else
      preload_phase = PreloadPhase::STEPS;

    owner.OnPreloadProgress(preload_progress);
    break;

  case PreloadPhase::WAITING:
  case PreloadPhase::STEPS:
    break;

  case PreloadPhase::DOWNLOAD:
    /* the forecast steps are as fresh as this preload */
    BeginPreloadDownloads();
    break;
  }

  return true;
}

bool
SkySightAPI::ResetPreload() noexcept
{
  if (preload_phase == PreloadPhase::IDLE)
    return false;

  request->CancelPreload();
  preload_layers.clear();
  preload_progress = {};
  preload_phase = PreloadPhase::IDLE;
  UpdatePendingDownloads();
  return true;
}

void
SkySightAPI::CancelPreload() noexcept
{
  if (ResetPreload())
    owner.OnPreloadCancelled();
}

void
SkySightAPI::FailPreload() noexcept
{
  if (ResetPreload())
    owner.OnPreloadFailed();
}

void
SkySightAPI::BeginPreloadDownloads() noexcept
{
  preload_phase = PreloadPhase::DOWNLOAD;

  unsigned cached = 0, left_out = 0, queued = 0, refused = 0;
  unsigned side_km = 0;
  try {
    for (const auto &i : PlanPreload(preload_layers, preload_location,
                                     cached, left_out, side_km))
      switch (request->DownloadTile({
            GetTilePath(*i.layer, i.level, i.frame.time, i.frame.updated,
                        i.tile),
            SkySight::GetTileKind(*i.layer),
            std::string{i.layer->GetTileLayerId(i.level)},
            i.frame.time,
            i.tile,
          }, SkySightRequest::TilePurpose::PRELOAD)) {
      case SkySightRequest::TileResult::QUEUED:
        ++queued;
        break;

      case SkySightRequest::TileResult::WANTED:
        /* counted when it was queued */
        break;

      case SkySightRequest::TileResult::REFUSED:
        /* the pilot must not take it for fetched */
        ++refused;
        break;
      }
  } catch (...) {
    LogError(std::current_exception(), "SkySight preload planning failed");
  }

  preload_layers.clear();
  preload_progress.cached += cached;
  preload_progress.left_out += left_out;
  preload_progress.total += queued + refused;
  preload_progress.completed += refused;
  preload_progress.failed += refused;

  if (preload_progress.completed >= preload_progress.total) {
    /* everything is in the cache already, or there is nothing */
    FinishPreload();
    return;
  }

  LogFmt("SkySight: preloading {} tiles of a {} km square, "
         "{} are left for another preload",
         queued, side_km, left_out);
  UpdatePendingDownloads();
  owner.OnPreloadProgress(preload_progress);
}

void
SkySightAPI::FinishPreload() noexcept
{
  const auto progress = preload_progress;
  preload_progress = {};
  preload_phase = PreloadPhase::IDLE;
  UpdatePendingDownloads();

  if (progress.cached + progress.total == 0)
    /* no forecast is published for the next hours */
    owner.OnPreloadFailed();
  else
    owner.OnPreloadFinished(progress);
}

void
SkySightAPI::OnPreloadTileFinished(bool success) noexcept
{
  if (preload_phase != PreloadPhase::DOWNLOAD)
    return;

  ++preload_progress.completed;
  if (!success)
    ++preload_progress.failed;

  if (preload_progress.completed >= preload_progress.total)
    FinishPreload();
  else
    owner.OnPreloadProgress(preload_progress);
}

void
SkySightAPI::OnPreloadAborted() noexcept
{
  if (preload_phase != PreloadPhase::DOWNLOAD)
    return;

  preload_progress.failed +=
    preload_progress.total - preload_progress.completed;
  preload_progress.completed = preload_progress.total;
  FinishPreload();
}

void
SkySightAPI::OnAvailabilityFinished(bool success) noexcept
{
  if (preload_phase != PreloadPhase::STEPS)
    return;

  if (success)
    BeginPreloadDownloads();
  else
    FailPreload();
}

void
SkySightAPI::ReconcileTileDownloads(
  const std::set<std::string, std::less<>> &desired_keys) noexcept
{
  request->ReconcileTileDownloads(desired_keys);
}

bool
SkySightAPI::HasPendingTileDownloads() const noexcept
{
  return request->HasPendingTileDownloads();
}

void
SkySightAPI::PollLayers() noexcept
{
  if (!IsConnected())
    return;

  const auto now = std::time(nullptr);
  if (layers_loaded && MetadataCacheFresh(last_layers_refresh, now))
    return;

  if (last_layers_request != 0 &&
      now < last_layers_request + LAYERS_RETRY_SECONDS)
    return;

  try {
    if (request->RequestLayers())
      last_layers_request = now;
  } catch (...) {
    LogError(std::current_exception(), "SkySight layers polling failed");
  }
}

void
SkySightAPI::PollAvailability() noexcept
{
  if (!IsConnected() || NeedsReconnect())
    return;

  if (!availability_queue.empty()) {
    RequestNextAvailability();
    return;
  }

  const auto *active = GetLayer(owner.GetActiveLayerId());
  const bool automatic = active != nullptr &&
    !active->SupportsLiveTiles() && owner.IsAutoUpdateEnabled();
  const bool initial = !availability_loaded && HasSelectedForecastLayer();
  const bool preload = preload_phase == PreloadPhase::WAITING;
  if (!availability_refresh_requested && !automatic && !initial &&
      !preload)
    return;

  const auto location = SnapLocation(preload
                                     ? preload_location
                                     : owner.GetForecastLocation());
  if (!location.IsValid()) {
    if (preload)
      FailPreload();
    return;
  }

  time_t interval = AVAILABILITY_REFRESH_SECONDS;
  if (preload)
    /* the pilot is waiting */
    interval = 0;
  else if (availability_refresh_requested ||
      (automatic && !IsSameLocation(location, availability_location)))
    interval = AVAILABILITY_MIN_SECONDS;
  else if (!availability_loaded)
    interval = AVAILABILITY_RETRY_SECONDS;

  const auto now = std::time(nullptr);
  if (last_availability_request != 0 &&
      now < last_availability_request + interval)
    return;

  try {
    const auto days = GetAvailabilityDays(now,
                                          owner.GetForecastDisplayOffset());
    availability_queue.assign(days.begin(), days.end());
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight forecast step polling failed");
    return;
  }

  availability_refresh_requested = false;
  availability_location = location;
  last_availability_request = now;
  availability_failures = 0;
  if (preload)
    preload_phase = PreloadPhase::STEPS;

  RequestNextAvailability();
}

void
SkySightAPI::RequestNextAvailability() noexcept
{
  if (availability_queue.empty())
    return;

  try {
    request->RequestAvailability(availability_location,
                                 availability_queue.front());
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight forecast step polling failed");
    availability_queue.clear();
    OnAvailabilityFinished(false);
  }
}

void
SkySightAPI::RebuildFrames()
{
  std::vector<SkySight::ForecastAvailability> days;
  days.reserve(availability.size());
  for (const auto &i : availability)
    days.push_back(i.second);

  const auto frames = SkySight::MergeFrames(days);
  for (auto &layer : layers) {
    if (layer.SupportsLiveTiles())
      continue;

    layer.frames = layer.daily
      ? SkySight::MergeDailyFrames(days, layer.id)
      : frames;
  }

  UpdateAutomaticForecastTimes();
}

bool
SkySightAPI::UpdateAutomaticForecastTimes() noexcept
{
  const auto now = std::time(nullptr);
  const auto utc_offset = owner.GetForecastDisplayOffset();
  const auto active_id = owner.GetActiveLayerId();

  bool active_changed = false;
  for (auto &layer : layers) {
    if (layer.SupportsLiveTiles() || !layer.UsesAutomaticForecastTime())
      continue;

    const auto time =
      SkySight::ChooseAutomaticForecastTime(layer, now, utc_offset);
    if (time == layer.forecast_time)
      continue;

    layer.forecast_time = time;
    active_changed = active_changed || layer == active_id;
  }

  return active_changed;
}

void
SkySightAPI::PollObservations() noexcept
{
  auto *active = GetLayer(owner.GetActiveLayerId());
  if (active == nullptr || !active->SupportsLiveTiles())
    return;

  /* the map may have moved under another satellite */
  if (UpdateLiveLayer(*active))
    owner.OnDataUpdated();

  if (!IsConnected() || NeedsReconnect())
    return;

  /* a newer image is of no use if its tiles may not be downloaded:
     it would only take the ones on the map away */
  if (observations_loaded && !owner.IsDownloadAllowed())
    return;

  const auto now = std::time(nullptr);
  const time_t interval = observations_loaded
    ? OBSERVATION_POLL_SECONDS
    : OBSERVATION_RETRY_SECONDS;
  if (last_observation_request != 0 &&
      now < last_observation_request + interval)
    return;

  try {
    if (request->RequestObservationStatus())
      last_observation_request = now;
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight observation status polling failed");
  }
}

bool
SkySightAPI::UpdateLiveLayer(SkySight::Layer &layer) const noexcept
{
  const auto location = owner.GetForecastLocation();
  if (!location.IsValid())
    return false;

  const auto *source = SkySight::FindObservationSource(
    observation_sources,
    SkySight::GetTileKind(layer) == SkySight::TileKind::RADAR,
    location);

  const time_t last_update = source != nullptr ? source->timestamp : 0;
  const unsigned interval = source != nullptr && source->interval > 0
    ? source->interval
    : SkySight::Layer::DEFAULT_LIVE_INTERVAL;
  const bool changed = last_update != layer.last_update ||
    interval != layer.live_interval;

  layer.last_update = last_update;
  layer.live_interval = interval;
  layer.live_bounds = source != nullptr
    ? source->bounds
    : GeoBounds::Invalid();
  return changed;
}

void
SkySightAPI::UpdatePendingDownloads() noexcept
{
  std::map<std::string, SkySightRequest::PendingDownloads,
           std::less<>> pending;
  try {
    pending = request->CountPendingDownloads();
  } catch (...) {
  }

  for (auto &layer : layers) {
    layer.pending_downloads = 0;
    std::set<time_t> preload_steps;

    const unsigned n_levels = std::max<std::size_t>(layer.levels.size(), 1);
    for (unsigned level = 0; level < n_levels; ++level)
      if (const auto i = pending.find(layer.GetTileLayerId(level));
          i != pending.end()) {
        layer.pending_downloads += i->second.view;
        preload_steps.insert(i->second.preload_steps.begin(),
                             i->second.preload_steps.end());
      }

    layer.pending_preload_steps = preload_steps.size();
  }
}

void
SkySightAPI::OnAuthenticated() noexcept
{
  PollLayers();
  owner.OnDataUpdated();
}

void
SkySightAPI::OnAccountRejected() noexcept
{
  /* nothing more will come of these */
  availability_queue.clear();
  request->CancelTileDownloads();
  FailPreload();
  UpdatePendingDownloads();
  owner.OnAccountStatusChanged();
}

void
SkySightAPI::OnAccountStatus() noexcept
{
  if (const auto &status = request->GetAccountStatus();
      status.state != SkySight::AccountStatus::State::UNKNOWN &&
      !status.has_access)
    /* without a subscription, there will be no tile grant */
    FailPreload();

  owner.OnAccountStatusChanged();
}

void
SkySightAPI::OnLayers(boost::json::value value) noexcept
{
  try {
    const auto active_layer_id = std::string{owner.GetActiveLayerId()};
    const auto displayed_layer_id = std::string{owner.GetDisplayedLayerId()};

    if (!ParseLayers(value, "SkySight layers parsing failed"))
      return;

    last_layers_refresh = std::time(nullptr);
    StoreMetadataCache(GetLayersCachePath(), value);
    owner.OnLayerCatalogChanged(active_layer_id, displayed_layer_id);
    owner.ReloadSelectedLayersFromProfile();
    RebuildFrames();

    owner.OnDataUpdated();
  } catch (...) {
    LogError(std::current_exception(), "SkySight layer catalog update failed");
  }
}

void
SkySightAPI::OnAvailability(time_t day, boost::json::value value) noexcept
{
  std::erase(availability_queue, day);

  try {
    availability[day] = SkySight::ParseAvailability(value);
    availability_loaded = true;

    /* yesterday's steps are of no use to anybody */
    const auto days = GetAvailabilityDays(std::time(nullptr),
                                          owner.GetForecastDisplayOffset());
    const time_t first = *std::min_element(days.begin(), days.end());
    std::erase_if(availability, [first](const auto &i) {
      return i.first < first;
    });

    RebuildFrames();
    StoreMetadataCache(GetAvailabilityCachePath(day), value);
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight forecast step parsing failed");
  }

  if (availability_queue.empty())
    OnAvailabilityFinished(true);

  owner.OnDataUpdated();
}

void
SkySightAPI::OnAvailabilityError([[maybe_unused]] time_t day) noexcept
{
  /* the request is tried again when SkySightRequest allows it, but
     not forever: the next round will come */
  if (++availability_failures >= AVAILABILITY_MAX_FAILURES) {
    availability_queue.clear();
    OnAvailabilityFinished(false);
  }

  owner.OnDataUpdated();
}

void
SkySightAPI::OnTileGrant() noexcept
{
  /* the grant is what PollObservations() was waiting for */
  PollObservations();
}

void
SkySightAPI::OnObservationStatus(boost::json::value value) noexcept
{
  try {
    observation_sources = SkySight::ParseObservationStatus(value);
    observations_loaded = true;
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight observation status parsing failed");
    return;
  }

  if (auto *active = GetLayer(owner.GetActiveLayerId());
      active != nullptr && active->SupportsLiveTiles() &&
      UpdateLiveLayer(*active))
    owner.OnDataUpdated();
}

void
SkySightAPI::OnTileDownloadStateChanged() noexcept
{
  UpdatePendingDownloads();
  owner.OnDataUpdated();
}

void
SkySightAPI::OnThrottle() noexcept
{
  owner.OnForecastThrottled();
  owner.OnDataUpdated();
}

void
SkySightAPI::OnThrottleEnded() noexcept
{
  owner.OnForecastResumed();
  owner.OnDataUpdated();
}
