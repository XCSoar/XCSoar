// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Provider.hpp"

#include "Weather/EUMETView/SatellitePageOverlay.hpp"
#include "Weather/OPERA/RadarPageOverlay.hpp"

static_assert(PageLayout::RADAR_PRODUCT_DEFAULT ==
              int(OPERA::DEFAULT_PRODUCT));
static_assert(PageLayout::RADAR_PRODUCT_COUNT == int(OPERA::PRODUCT_COUNT));
static_assert(PageLayout::SATELLITE_LAYER_DEFAULT == EUMETView::DEFAULT_LAYER);
static_assert(PageLayout::SATELLITE_LAYER_COUNT ==
              int(EUMETView::LAYER_COUNT));
static_assert(PageLayout::EUMET_LAYER_COUNT ==
              PageLayout::RADAR_PRODUCT_COUNT +
              PageLayout::SATELLITE_LAYER_COUNT);

namespace EUMET {

int
GetActiveLayer() noexcept
{
  if (const int layer = EUMETView::GetActiveLayer(); layer >= 0)
    return PageLayout::RADAR_PRODUCT_COUNT + layer;

  return OPERA::GetActiveProduct();
}

void
ActivatePageOverlay(int layer) noexcept
{
  if (!IsValidLayer(layer))
    return;

  const int previous = GetActiveLayer();
  if (previous >= 0 && IsRadarLayer(previous) != IsRadarLayer(layer)) {
    DeactivatePageOverlay();

    /* A suspended source deliberately remains active during a pan. */
    if (GetActiveLayer() >= 0)
      return;
  }

  if (IsRadarLayer(layer))
    OPERA::ActivatePageOverlay(
      OPERA::GetProduct(unsigned(GetRadarProduct(layer))).id);
  else
    EUMETView::ActivatePageOverlay(GetSatelliteLayer(layer));
}

void
DeactivatePageOverlay() noexcept
{
  OPERA::DeactivatePageOverlay();
  EUMETView::DeactivatePageOverlay();
}

void
OnProjectionModified() noexcept
{
  const int layer = GetActiveLayer();
  if (IsRadarLayer(layer))
    OPERA::OnProjectionModified();
  else if (IsSatelliteLayer(layer))
    EUMETView::OnProjectionModified();
}

void
SuspendForPan() noexcept
{
  const int layer = GetActiveLayer();
  if (IsRadarLayer(layer))
    OPERA::SuspendForPan();
  else if (IsSatelliteLayer(layer))
    EUMETView::SuspendForPan();
}

void
ResumeAfterPan() noexcept
{
  OPERA::ResumeAfterPan();
  EUMETView::ResumeAfterPan();
}

BrokenDateTime
GetDisplayedFrameTime(int layer) noexcept
{
  if (IsRadarLayer(layer))
    return OPERA::GetDisplayedFrameTime();
  if (IsSatelliteLayer(layer))
    return EUMETView::GetDisplayedFrameTime();
  return BrokenDateTime::Invalid();
}

} // namespace EUMET
