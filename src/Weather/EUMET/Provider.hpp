// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "PageSettings.hpp"
#include "time/BrokenDateTime.hpp"

/** The EUMET provider and its OPERA/EUMETView layers. */
namespace EUMET {

constexpr bool
IsRadarLayer(int layer) noexcept
{
  return layer >= 0 && layer < PageLayout::RADAR_PRODUCT_COUNT;
}

constexpr bool
IsSatelliteLayer(int layer) noexcept
{
  return layer >= PageLayout::RADAR_PRODUCT_COUNT &&
    layer < PageLayout::EUMET_LAYER_COUNT;
}

constexpr bool
IsValidLayer(int layer) noexcept
{
  return IsRadarLayer(layer) || IsSatelliteLayer(layer);
}

constexpr int
GetRadarProduct(int layer) noexcept
{
  return layer;
}

constexpr int
GetSatelliteLayer(int layer) noexcept
{
  return layer - PageLayout::RADAR_PRODUCT_COUNT;
}

/** The active combined layer index, or -1 when EUMET is inactive. */
[[nodiscard]]
int GetActiveLayer() noexcept;

/** Activate one layer, retiring the other source when necessary. */
void ActivatePageOverlay(int layer) noexcept;

/** Deactivate both sources, respecting their pan suspension. */
void DeactivatePageOverlay() noexcept;

void OnProjectionModified() noexcept;
void SuspendForPan() noexcept;
void ResumeAfterPan() noexcept;

/** The displayed frame for @p layer, if its visible tiles agree. */
[[nodiscard]]
BrokenDateTime GetDisplayedFrameTime(int layer) noexcept;

} // namespace EUMET
