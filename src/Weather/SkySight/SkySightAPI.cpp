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
    });
  } catch (...) {
    LogError(std::current_exception(), "SkySight tile queueing failed");
  }
}

void
SkySightAPI::CancelTileDownloads() noexcept
{
  request->CancelTileDownloads();
}

SkySightCache::Usage
SkySightAPI::ClearDownloadedData() noexcept
{
  request->CancelTileDownloads();
  UpdatePendingDownloads();
  superseded_tiles = {};
  return SkySightCache::ClearDownloadedData(cache_path);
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
  if (!availability_refresh_requested && !automatic && !initial)
    return;

  const auto location = SnapLocation(owner.GetForecastLocation());
  if (!location.IsValid())
    return;

  time_t interval = AVAILABILITY_REFRESH_SECONDS;
  if (availability_refresh_requested ||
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
  for (auto &layer : layers) {
    layer.pending_downloads = 0;

    const unsigned n_levels = std::max<std::size_t>(layer.levels.size(), 1);
    for (unsigned level = 0; level < n_levels; ++level)
      layer.pending_downloads +=
        request->CountPendingDownloads(layer.GetTileLayerId(level));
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
  availability_queue.clear();
  UpdatePendingDownloads();
  owner.OnAccountStatusChanged();
}

void
SkySightAPI::OnAccountStatus() noexcept
{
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
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight forecast step parsing failed");
    owner.OnDataUpdated();
    return;
  }

  StoreMetadataCache(GetAvailabilityCachePath(day), value);
  owner.OnDataUpdated();
}

void
SkySightAPI::OnAvailabilityError([[maybe_unused]] time_t day) noexcept
{
  /* the request is tried again when SkySightRequest allows it, but
     not forever: the next round will come */
  if (++availability_failures >= AVAILABILITY_MAX_FAILURES)
    availability_queue.clear();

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
