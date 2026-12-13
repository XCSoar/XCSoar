// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Layers.hpp"
#include "Formatter/LocalTimeFormatter.hpp"
#include "util/StaticString.hxx"

#include <chrono>

namespace SkySight {

[[nodiscard]] inline StaticString<32>
FormatForecastTimeLabel(const Layer &layer, time_t forecast_time,
                        RoughTimeDelta utc_offset) noexcept
{
  StaticString<32> label;
  if (forecast_time <= 0)
    return label;

  /* the time of a daily forecast is the label of a calendar date,
     not an instant: shifting it to local time would show the wrong
     day west of Greenwich */
  label = FormatLocalDateTimeYYYYMMDDHHMM(
    TimeStamp(std::chrono::duration<double>(forecast_time)),
    layer.daily ? RoughTimeDelta{} : utc_offset).c_str();

  if (layer.daily)
    /* keep "YYYY-MM-DD" */
    label.Truncate(10);

  return label;
}

} // namespace SkySight
