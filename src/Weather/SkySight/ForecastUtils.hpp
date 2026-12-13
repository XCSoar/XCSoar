// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Layers.hpp"
#include "time/RoughTime.hpp"

#include <algorithm>
#include <iterator>
#include <vector>

namespace SkySight {

inline constexpr time_t SECONDS_PER_DAY = 24 * 60 * 60;

/**
 * 00:00 UTC of the calendar date the pilot's clock shows at @p now.
 * A daily forecast is labelled with a date, and that label is this
 * instant.
 */
[[nodiscard]] constexpr time_t
GetLocalForecastDay(time_t now, RoughTimeDelta utc_offset) noexcept
{
  const time_t local = now + utc_offset.AsSeconds();
  return local > 0 ? local / SECONDS_PER_DAY * SECONDS_PER_DAY : 0;
}

/**
 * The step of @p layer that a time chosen by the pilot stands for.
 * The choice is kept when the pilot changes the layer, so it may come
 * from a layer with a step every half hour; a daily forecast has one
 * step for the whole of the pilot's calendar date.
 */
[[nodiscard]] inline time_t
GetForecastStepTime(const Layer &layer, time_t chosen,
                    RoughTimeDelta utc_offset) noexcept
{
  return layer.daily && chosen > 0
    ? GetLocalForecastDay(chosen, utc_offset)
    : chosen;
}

/**
 * The time to remember when the pilot chooses @p step of @p layer;
 * GetForecastStepTime() leads back from it to the step.  For a daily
 * forecast this is noon on the pilot's clock: it names that date
 * east and west of Greenwich alike, and it is a sensible time of day
 * on the other layers.
 */
[[nodiscard]] inline time_t
GetChosenForecastTime(const Layer &layer, time_t step,
                      RoughTimeDelta utc_offset) noexcept
{
  return layer.daily && step > 0
    ? step + SECONDS_PER_DAY / 2 - utc_offset.AsSeconds()
    : step;
}

template<typename Range, typename GetTime>
[[nodiscard]] inline time_t
ChooseClosestForecastTime(const Range &values, GetTime get_time, time_t now)
  noexcept(noexcept(get_time(*std::begin(values))))
{
  time_t latest_past = 0;
  time_t earliest_future = 0;
  for (const auto &value : values) {
    const auto time = get_time(value);
    if (time <= 0)
      continue;

    if (time <= now)
      latest_past = std::max(latest_past, time);
    else if (earliest_future == 0 || time < earliest_future)
      earliest_future = time;
  }

  return latest_past != 0 ? latest_past : earliest_future;
}

/**
 * Pick the forecast represented by AUTO: the step that is current at
 * @p now, or the first one to come.  A daily forecast belongs to a
 * calendar date; it is the pilot's date that counts, which is ahead
 * of or behind the UTC date for half of the world.
 *
 * @return the valid time of the chosen step, 0 if there is none
 */
[[nodiscard]] inline time_t
ChooseAutomaticForecastTime(const Layer &layer, time_t now,
                            RoughTimeDelta utc_offset) noexcept
{
  if (layer.daily) {
    const time_t today = GetLocalForecastDay(now, utc_offset);
    if (layer.FindFrame(today) != nullptr)
      return today;

    /* not published (yet): fall back to the nearest day there is */
    now = today;
  }

  return ChooseClosestForecastTime(
    layer.frames,
    [](const ForecastFrame &frame) noexcept {
      return frame.time;
    }, now);
}

/** The valid times the pilot can choose from, oldest first. */
[[nodiscard]] inline std::vector<time_t>
GetSelectableForecastTimes(const Layer &layer)
{
  std::vector<time_t> times;
  times.reserve(layer.frames.size());

  for (const auto &frame : layer.frames)
    if (frame.time > 0)
      times.push_back(frame.time);

  std::sort(times.begin(), times.end());
  times.erase(std::unique(times.begin(), times.end()), times.end());
  return times;
}

/**
 * The steps right before and right after @p time, the earlier one
 * first: where one press of an arrow takes the pilot from there.  At
 * either end of the forecast there is only one.
 */
[[nodiscard]] inline std::vector<ForecastFrame>
GetAdjacentForecastFrames(const Layer &layer, time_t time)
{
  time_t before = 0, after = 0;
  for (const auto &frame : layer.frames) {
    if (frame.time <= 0)
      continue;

    if (frame.time < time)
      before = std::max(before, frame.time);
    else if (frame.time > time && (after == 0 || frame.time < after))
      after = frame.time;
  }

  std::vector<ForecastFrame> result;
  for (const time_t i : {before, after})
    if (const auto *frame = layer.FindFrame(i);
        i > 0 && frame != nullptr)
      result.push_back(*frame);

  return result;
}

/** How far ahead of the clock a preload reaches. */
inline constexpr time_t PRELOAD_SECONDS = 8 * 60 * 60;

/**
 * The steps worth keeping for a flight without a network: from the
 * step that is current at @p now to the one that will be current
 * #PRELOAD_SECONDS later, oldest first.  For a daily forecast this
 * is the pilot's day.
 */
[[nodiscard]] inline std::vector<ForecastFrame>
GetForecastPreloadFrames(const Layer &layer, time_t now,
                         RoughTimeDelta utc_offset)
{
  std::vector<ForecastFrame> result;

  if (layer.daily) {
    if (const auto *frame =
          layer.FindFrame(GetLocalForecastDay(now, utc_offset));
        frame != nullptr)
      result.push_back(*frame);
    return result;
  }

  const time_t first = ChooseAutomaticForecastTime(layer, now, utc_offset);
  const time_t last = now + PRELOAD_SECONDS;

  for (const auto &frame : layer.frames)
    if (frame.time > 0 && frame.time >= first && frame.time <= last)
      result.push_back(frame);

  std::sort(result.begin(), result.end(),
            [](const ForecastFrame &a, const ForecastFrame &b) noexcept {
              return a.time < b.time;
            });
  return result;
}

} // namespace SkySight
