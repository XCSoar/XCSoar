// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestSkySight.hpp"
#include "Weather/SkySight/ForecastUtils.hpp"
#include "TestUtil.hpp"

namespace {

constexpr time_t HOUR = 60 * 60;
constexpr time_t DAY = 24 * HOUR;

/** Half-hourly steps, as the server publishes them. */
[[nodiscard]] std::vector<SkySight::ForecastFrame>
MakeSteps(time_t begin, time_t end, time_t updated)
{
  std::vector<SkySight::ForecastFrame> frames;
  for (time_t time = begin; time < end; time += HOUR / 2)
    frames.push_back({time, updated});
  return frames;
}

void
TestLocalForecastDay()
{
  const RoughTimeDelta utc{};

  ok1(SkySight::GetLocalForecastDay(10 * DAY + 5 * HOUR, utc) == 10 * DAY);

  /* late evening UTC is already tomorrow in eastern Australia */
  ok1(SkySight::GetLocalForecastDay(10 * DAY + 15 * HOUR,
                                    RoughTimeDelta::FromHours(10)) ==
      11 * DAY);

  /* and early morning UTC is still yesterday in Hawaii */
  ok1(SkySight::GetLocalForecastDay(10 * DAY + 5 * HOUR,
                                    RoughTimeDelta::FromHours(-10)) ==
      9 * DAY);

  ok1(SkySight::GetLocalForecastDay(0, RoughTimeDelta::FromHours(-10)) == 0);
}

void
TestChosenForecastTime()
{
  const auto sydney = RoughTimeDelta::FromHours(11);
  const auto california = RoughTimeDelta::FromHours(-8);

  /* a step every half hour is chosen as it is */
  SkySight::Layer layer;
  ok1(SkySight::GetForecastStepTime(layer, 10 * DAY + HOUR, sydney) ==
      10 * DAY + HOUR);
  ok1(SkySight::GetChosenForecastTime(layer, 10 * DAY + HOUR, sydney) ==
      10 * DAY + HOUR);

  layer.daily = true;

  /* 17:00 in California is 01:00 UTC of the next date, and still
     the flight of this date */
  ok1(SkySight::GetForecastStepTime(layer, 11 * DAY + HOUR, california) ==
      10 * DAY);

  /* 10:00 in Sydney is 23:00 UTC of the date before */
  ok1(SkySight::GetForecastStepTime(layer, 10 * DAY - HOUR, sydney) ==
      10 * DAY);

  /* midnight UTC is a time of day like any other */
  ok1(SkySight::GetForecastStepTime(layer, 11 * DAY, california) ==
      10 * DAY);
  ok1(SkySight::GetForecastStepTime(layer, 0, california) == 0);

  /* a chosen day is remembered as noon on the pilot's clock, which
     leads back to that day */
  ok1(SkySight::GetChosenForecastTime(layer, 10 * DAY, california) ==
      10 * DAY + 20 * HOUR);
  ok1(SkySight::GetChosenForecastTime(layer, 10 * DAY, sydney) ==
      10 * DAY + HOUR);
  ok1(SkySight::GetChosenForecastTime(layer, 0, sydney) == 0);

  for (const int hours : {-11, -8, 0, 11, 13}) {
    const auto offset = RoughTimeDelta::FromHours(hours);
    ok1(SkySight::GetForecastStepTime(
          layer, SkySight::GetChosenForecastTime(layer, 10 * DAY, offset),
          offset) == 10 * DAY);
  }
}

void
TestAutomaticForecastTime()
{
  const RoughTimeDelta utc{};
  const time_t now = 10 * DAY + 7 * HOUR + 40 * 60;

  SkySight::Layer layer;
  ok1(SkySight::ChooseAutomaticForecastTime(layer, now, utc) == 0);

  layer.frames = MakeSteps(10 * DAY + 6 * HOUR, 10 * DAY + 12 * HOUR, 1);
  ok1(SkySight::ChooseAutomaticForecastTime(layer, now, utc) ==
      10 * DAY + 7 * HOUR + 30 * 60);

  /* the local time zone does not move an instant */
  ok1(SkySight::ChooseAutomaticForecastTime(
        layer, now, RoughTimeDelta::FromHours(10)) ==
      10 * DAY + 7 * HOUR + 30 * 60);

  /* before the first step: the first one to come */
  ok1(SkySight::ChooseAutomaticForecastTime(layer, 10 * DAY, utc) ==
      10 * DAY + 6 * HOUR);

  /* after the last step: the last one */
  ok1(SkySight::ChooseAutomaticForecastTime(layer, 11 * DAY, utc) ==
      10 * DAY + 11 * HOUR + 30 * 60);

  layer.frames.push_back({0, 1});
  ok1(SkySight::ChooseAutomaticForecastTime(layer, 10 * DAY, utc) ==
      10 * DAY + 6 * HOUR);
}

void
TestAutomaticDailyForecastTime()
{
  SkySight::Layer layer;
  layer.daily = true;
  layer.frames = {{10 * DAY, 1}, {11 * DAY, 1}};

  const time_t evening = 10 * DAY + 15 * HOUR;
  ok1(SkySight::ChooseAutomaticForecastTime(layer, evening,
                                            RoughTimeDelta{}) == 10 * DAY);

  /* the pilot's date counts, not the UTC date */
  ok1(SkySight::ChooseAutomaticForecastTime(
        layer, evening, RoughTimeDelta::FromHours(10)) == 11 * DAY);

  /* the pilot's day is not published: the nearest one there is */
  ok1(SkySight::ChooseAutomaticForecastTime(
        layer, 10 * DAY + 5 * HOUR, RoughTimeDelta::FromHours(-10)) ==
      10 * DAY);
  ok1(SkySight::ChooseAutomaticForecastTime(
        layer, 12 * DAY + 5 * HOUR, RoughTimeDelta{}) == 11 * DAY);
}

void
TestSelectableForecastTimes()
{
  SkySight::Layer layer;
  ok1(SkySight::GetSelectableForecastTimes(layer).empty());

  layer.frames = {{300, 1}, {100, 1}, {0, 1}, {300, 2}, {200, 1}};
  const auto times = SkySight::GetSelectableForecastTimes(layer);
  ok1(times.size() == 3);
  ok1(times[0] == 100);
  ok1(times[1] == 200);
  ok1(times[2] == 300);
}

void
TestForecastPreloadFrames()
{
  const time_t now = 10 * DAY + 7 * HOUR + 10 * 60;

  SkySight::Layer layer;
  ok1(SkySight::GetForecastPreloadFrames(layer, now,
                                         RoughTimeDelta{}).empty());

  layer.frames = MakeSteps(10 * DAY, 11 * DAY + 12 * HOUR, 7);

  /* from the current step to the one that will be current in eight
     hours */
  auto frames = SkySight::GetForecastPreloadFrames(layer, now,
                                                   RoughTimeDelta{});
  ok1(frames.size() == 17);
  ok1(frames.front().time == 10 * DAY + 7 * HOUR);
  ok1(frames.front().updated == 7);
  ok1(frames.back().time == 10 * DAY + 15 * HOUR);

  /* the same wherever the pilot is: at 17:10 in eastern Australia,
     the eight hours pass midnight there */
  frames = SkySight::GetForecastPreloadFrames(
    layer, now, RoughTimeDelta::FromHours(10));
  ok1(frames.size() == 17);
  ok1(frames.front().time == 10 * DAY + 7 * HOUR);
  ok1(frames.back().time == 10 * DAY + 15 * HOUR);

  /* into the next UTC day */
  frames = SkySight::GetForecastPreloadFrames(
    layer, 10 * DAY + 20 * HOUR, RoughTimeDelta{});
  ok1(frames.size() == 17);
  ok1(frames.front().time == 10 * DAY + 20 * HOUR);
  ok1(frames.back().time == 11 * DAY + 4 * HOUR);

  /* no further than the forecast reaches */
  frames = SkySight::GetForecastPreloadFrames(
    layer, 11 * DAY + 9 * HOUR, RoughTimeDelta{});
  ok1(frames.size() == 6);
  ok1(frames.back().time == 11 * DAY + 11 * HOUR + 30 * 60);

  /* nothing is published for the next eight hours */
  ok1(SkySight::GetForecastPreloadFrames(layer, 8 * DAY,
                                         RoughTimeDelta{}).empty());

  SkySight::Layer daily;
  daily.daily = true;
  daily.frames = {{10 * DAY, 3}, {11 * DAY, 4}};

  frames = SkySight::GetForecastPreloadFrames(daily, now,
                                              RoughTimeDelta{});
  ok1(frames.size() == 1);
  ok1(frames.front().time == 10 * DAY);
  ok1(frames.front().updated == 3);

  frames = SkySight::GetForecastPreloadFrames(
    daily, 10 * DAY + 15 * HOUR, RoughTimeDelta::FromHours(10));
  ok1(frames.size() == 1);
  ok1(frames.front().time == 11 * DAY);

  ok1(SkySight::GetForecastPreloadFrames(daily, 12 * DAY + HOUR,
                                         RoughTimeDelta{}).empty());
}

void
TestLayerState()
{
  SkySight::Layer layer{"wind-surface", "Surface wind", "", false, 1, 7};
  ok1(layer == "wind-surface");
  ok1(!(layer == "wind"));
  ok1(!(SkySight::Layer{} == ""));
  ok1(!layer.SupportsLiveTiles());
  ok1(!layer.ShouldShowUpdating());
  ok1(layer.FindFrame(100) == nullptr);

  layer.frames = {{100, 1}, {200, 2}};
  ok1(layer.FindFrame(150) == nullptr);
  ok1(layer.FindFrame(200) != nullptr &&
      layer.FindFrame(200)->updated == 2);

  layer.pending_downloads = 3;
  ok1(layer.ShouldShowUpdating());

  layer.forecast_time = 200;
  layer.forecast_time_mode = SkySight::ForecastTimeMode::Fixed;

  /* a new catalogue keeps what the pilot has chosen */
  SkySight::Layer replacement{"wind-surface", "Wind (surface)", "", false,
                              1, 7};
  replacement.revision = 2;
  replacement.CopyRuntimeStateFrom(layer);
  ok1(replacement.name == "Wind (surface)");
  ok1(replacement.revision == 2);
  ok1(replacement.frames.size() == 2);
  ok1(replacement.forecast_time == 200);
  ok1(!replacement.UsesAutomaticForecastTime());

  SkySight::Layer satellite{"satellite", "Satellite", "", true};
  ok1(satellite.SupportsLiveTiles());
}

void
TestAdjacentForecastFrames()
{
  SkySight::Layer layer{"thermal-height", "Thermal height", "", false};
  layer.frames = {{300, 13}, {100, 11}, {0, 9}, {400, 14}, {200, 12}};

  /* the steps on either side, whatever the order of the list */
  auto frames = SkySight::GetAdjacentForecastFrames(layer, 200);
  ok1(frames.size() == 2);
  ok1(frames[0].time == 100 && frames[0].updated == 11);
  ok1(frames[1].time == 300 && frames[1].updated == 13);

  /* the ends of the forecast */
  frames = SkySight::GetAdjacentForecastFrames(layer, 100);
  ok1(frames.size() == 1 && frames[0].time == 200);
  frames = SkySight::GetAdjacentForecastFrames(layer, 400);
  ok1(frames.size() == 1 && frames[0].time == 300);

  /* a time that is no step */
  frames = SkySight::GetAdjacentForecastFrames(layer, 250);
  ok1(frames.size() == 2 && frames[0].time == 200 &&
      frames[1].time == 300);
  frames = SkySight::GetAdjacentForecastFrames(layer, 50);
  ok1(frames.size() == 1 && frames[0].time == 100);
  frames = SkySight::GetAdjacentForecastFrames(layer, 900);
  ok1(frames.size() == 1 && frames[0].time == 400);

  layer.frames = {{200, 12}};
  ok1(SkySight::GetAdjacentForecastFrames(layer, 200).empty());
  layer.frames.clear();
  ok1(SkySight::GetAdjacentForecastFrames(layer, 200).empty());

  /* the same tile of the same step of the same level, or not */
  using Tile = SkySight::ForecastTile;
  const Tile tile{&layer, 1, {200, 12}, {7, 116, 75}};
  ok1((tile == Tile{&layer, 1, {200, 12}, {7, 116, 75}}));
  ok1((!(tile == Tile{&layer, 2, {200, 12}, {7, 116, 75}})));
  ok1((!(tile == Tile{&layer, 1, {300, 12}, {7, 116, 75}})));
  ok1((!(tile == Tile{&layer, 1, {200, 13}, {7, 116, 75}})));
  ok1((!(tile == Tile{&layer, 1, {200, 12}, {7, 117, 75}})));
}

void
TestPreloadProgress()
{
  /* everything was in the cache already */
  SkySight::PreloadProgress progress;
  progress.cached = 40;
  ok1(progress.GetReady() == 40);
  ok1(progress.GetWanted() == 40);
  ok1(progress.IsComplete());

  /* all of it has been downloaded */
  progress.total = 60;
  progress.completed = 60;
  ok1(progress.GetReady() == 100);
  ok1(progress.GetWanted() == 100);
  ok1(progress.IsComplete());

  /* a tile that failed is not ready */
  progress.failed = 5;
  ok1(progress.GetReady() == 95);
  ok1(progress.GetWanted() == 100);
  ok1(!progress.IsComplete());

  /* neither is one that was left for another preload */
  progress.failed = 0;
  progress.left_out = 20;
  ok1(progress.GetReady() == 100);
  ok1(progress.GetWanted() == 120);
  ok1(!progress.IsComplete());
}

void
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

} // namespace

void
TestSkySightForecastUtils()
{
  TestLocalForecastDay();
  TestChosenForecastTime();
  TestAutomaticForecastTime();
  TestAutomaticDailyForecastTime();
  TestSelectableForecastTimes();
  TestForecastPreloadFrames();
  TestPreloadProgress();
  TestLayerState();
  TestAdjacentForecastFrames();
  TestLayerLevels();
}
