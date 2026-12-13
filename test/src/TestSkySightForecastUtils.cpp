// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestSkySight.hpp"
#include "Weather/SkySight/ForecastUtils.hpp"
#include "TestUtil.hpp"

static void
TestForecastPreloadSelection()
{
  constexpr time_t DAY = 24 * 60 * 60;
  constexpr time_t NOW = 10 * DAY + 7 * 60 * 60;

  SkySight::Layer layer;
  layer.forecast_datafiles = {
    {9 * DAY + 23 * 60 * 60, "previous"},
    {10 * DAY + 12 * 60 * 60, "later"},
    {10 * DAY + 6 * 60 * 60, "earlier"},
    {11 * DAY + 6 * 60 * 60, "tomorrow"},
    {10 * DAY + 8 * 60 * 60, ""},
  };

  auto selected = SkySight::GetForecastPreloadDatafiles(layer, NOW);
  ok1(selected.size() == 3);
  ok1(selected[0]->time == 10 * DAY + 6 * 60 * 60);
  ok1(selected[1]->time == 10 * DAY + 12 * 60 * 60);
  ok1(selected[2]->time == 11 * DAY + 6 * 60 * 60);

  layer.id = "pfdtot";
  selected = SkySight::GetForecastPreloadDatafiles(layer, NOW);
  ok1(selected.size() == 2);
  ok1(selected[0]->time == 10 * DAY + 6 * 60 * 60);
  ok1(selected[1]->time == 11 * DAY + 6 * 60 * 60);

  ok1(SkySight::GetForecastCatalogStart(NOW) == NOW);
  ok1(SkySight::GetForecastCatalogStart(DAY / 2) == DAY / 2);

  ok1(SkySight::HasForecastCatalogLinks(layer));
  const auto selectable = SkySight::GetSelectableForecastTimes(layer);
  ok1(selectable.size() == 3);
  ok1(selectable[0] == 9 * DAY + 23 * 60 * 60);
  ok1(selectable[1] == 10 * DAY + 6 * 60 * 60);
  ok1(selectable[2] == 11 * DAY + 6 * 60 * 60);

  for (auto &datafile : layer.forecast_datafiles)
    datafile.link.clear();
  ok1(!SkySight::HasForecastCatalogLinks(layer));
}

static void
TestForecastBusyState()
{
  SkySight::Layer layer;

  ok1(!layer.HasPendingForecastMetadata());
  ok1(!layer.ShouldShowUpdating());
  layer.RequestForecastMetadata(SkySight::ForecastMetadataIntent::Refresh);
  ok1(layer.HasPendingForecastMetadata());
  ok1(layer.ShouldShowUpdating());
  layer.forecast_datafiles.emplace_back(1, "cached");
  ok1(!layer.ShouldShowUpdating());
  layer.RequestForecastMetadata(
    SkySight::ForecastMetadataIntent::ActiveDefault);
  ok1(layer.forecast_metadata_intent ==
      SkySight::ForecastMetadataIntent::ActiveDefault);
  layer.RequestForecastMetadata(SkySight::ForecastMetadataIntent::Refresh);
  ok1(layer.forecast_metadata_intent ==
      SkySight::ForecastMetadataIntent::ActiveDefault);
  layer.RequestForecastMetadata(SkySight::ForecastMetadataIntent::PreloadAll);
  ok1(layer.forecast_metadata_intent ==
      SkySight::ForecastMetadataIntent::PreloadAll);
  layer.ClearForecastMetadataRequest();
  ok1(!layer.HasPendingForecastMetadata());
  layer.decoding = true;
  ok1(layer.ShouldShowUpdating());
  layer.decoding = false;
  layer.pending_downloads = 1;
  ok1(layer.ShouldShowUpdating());
}

static void
TestCachedForecastMerge()
{
  SkySight::Layer layer;
  layer.forecast_datafiles = {
    {300, "three-hundred"},
    {100, "one-hundred"},
  };
  layer.forecast_time = 200;

  const std::vector<time_t> cached_times{400, 300, 200};
  SkySight::MergeCachedForecastTimes(layer, cached_times, 250);

  ok1(layer.forecast_datafiles.size() == 4);
  ok1(layer.forecast_datafiles[0].time == 400);
  ok1(layer.forecast_datafiles[1].time == 300);
  ok1(layer.forecast_datafiles[2].time == 200);
  ok1(layer.forecast_datafiles[3].time == 100);
  ok1(layer.forecast_datafiles[1].link == "three-hundred");
  ok1(layer.forecast_datafiles[2].link.empty());
  ok1(layer.forecast_time == 200);
  ok1(layer.from == 100);
  ok1(layer.to == 400);

  layer.forecast_time = 999;
  SkySight::MergeCachedForecastTimes(layer, cached_times, 250);
  ok1(layer.forecast_time == 200);
  ok1(layer.forecast_datafiles.size() == 4);

  layer.forecast_time = 100;
  SkySight::MergeCachedForecastTimes(layer, cached_times, 250);
  ok1(layer.forecast_time == 200);

  layer.forecast_time_mode = SkySight::ForecastTimeMode::Fixed;
  layer.forecast_time = 100;
  SkySight::MergeCachedForecastTimes(layer, cached_times, 250);
  ok1(layer.forecast_time == 100);
}

static void
TestAutomaticForecastSelection()
{
  constexpr time_t DAY = 24 * 60 * 60;
  constexpr time_t NOW = 10 * DAY + 7 * 60 * 60;

  SkySight::Layer layer;
  layer.forecast_datafiles = {
    {9 * DAY + 12 * 60 * 60, "yesterday"},
    {10 * DAY + 12 * 60 * 60, "today"},
    {11 * DAY + 12 * 60 * 60, "tomorrow"},
  };

  ok1(SkySight::ChooseAutomaticForecastTime(layer, NOW) ==
      9 * DAY + 12 * 60 * 60);

  layer.id = "pfdtot";
  ok1(SkySight::ChooseAutomaticForecastTime(layer, NOW) ==
      10 * DAY + 12 * 60 * 60);

  layer.forecast_datafiles.emplace_back(10 * DAY + 6 * 60 * 60,
                                        "today-earlier");
  ok1(SkySight::ChooseAutomaticForecastTime(layer, NOW) ==
      10 * DAY + 6 * 60 * 60);

  layer.forecast_datafiles.erase(
    std::remove_if(layer.forecast_datafiles.begin(),
                   layer.forecast_datafiles.end(),
                   [](const auto &datafile) {
                     return SkySight::GetForecastDayBucket(datafile.time) == 10;
                   }),
    layer.forecast_datafiles.end());
  ok1(SkySight::ChooseAutomaticForecastTime(layer, NOW) ==
      9 * DAY + 12 * 60 * 60);
}

static void
TestLayerLevels()
{
  const std::vector<SkySight::LayerLevel> levels{
    {1000, "wave-1000m", 1},
    {2000, "wave-2000m", 1},
    {3000, "wave-3000m", 1},
  };

  /* the closest level, whatever the map showed before */
  ok1(SkySight::ChooseLevel(levels, 0, 0) == 0);
  ok1(SkySight::ChooseLevel(levels, -200, 2) == 0);
  ok1(SkySight::ChooseLevel(levels, 1200, 0) == 0);
  ok1(SkySight::ChooseLevel(levels, 1200, 2) == 0);
  ok1(SkySight::ChooseLevel(levels, 2100, 0) == 1);
  ok1(SkySight::ChooseLevel(levels, 9000, 0) == 2);

  /* no flipping around the middle between two levels: the aircraft
     has to be 100 m beyond it */
  ok1(SkySight::ChooseLevel(levels, 1550, 0) == 0);
  ok1(SkySight::ChooseLevel(levels, 1550, 1) == 1);
  ok1(SkySight::ChooseLevel(levels, 1450, 1) == 1);
  ok1(SkySight::ChooseLevel(levels, 1450, 0) == 0);
  ok1(SkySight::ChooseLevel(levels, 1610, 0) == 1);
  ok1(SkySight::ChooseLevel(levels, 1390, 1) == 0);

  /* levels closer to each other than that are left all the same */
  const std::vector<SkySight::LayerLevel> close{
    {1000, "a", 1},
    {1200, "b", 1},
  };
  ok1(SkySight::ChooseLevel(close, 1120, 0) == 0);
  ok1(SkySight::ChooseLevel(close, 1160, 0) == 1);
  ok1(SkySight::ChooseLevel(close, 5000, 0) == 1);
  ok1(SkySight::ChooseLevel(close, 1080, 1) == 1);
  ok1(SkySight::ChooseLevel(close, 1040, 1) == 0);
  ok1(SkySight::ChooseLevel(close, 0, 1) == 0);

  /* nothing was shown before */
  ok1(SkySight::ChooseLevel(levels, 1550, 99) == 1);
  ok1(SkySight::ChooseLevel({}, 1550, 0) == 0);

  /* a new catalogue keeps the altitude the pilot has chosen, even if
     the levels are others now */
  SkySight::Layer layer;
  layer.levels = levels;
  layer.level = 2;
  layer.level_auto = false;

  SkySight::Layer replacement;
  replacement.levels = {
    {500, "wave-500m", 2},
    {3000, "wave-3000m", 2},
    {5000, "wave-5000m", 2},
  };
  replacement.CopyRuntimeStateFrom(layer);
  ok1(replacement.level == 1);
  ok1(!replacement.level_auto);
  ok1(replacement.GetTileLayerId() == "wave-3000m");

  /* that altitude is gone */
  layer.level = 0;
  SkySight::Layer other;
  other.levels = replacement.levels;
  other.CopyRuntimeStateFrom(layer);
  ok1(other.level == 0);
}

void
TestSkySightForecastUtils()
{
  TestForecastPreloadSelection();
  TestForecastBusyState();
  TestCachedForecastMerge();
  TestAutomaticForecastSelection();
  TestLayerLevels();
}
