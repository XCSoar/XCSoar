// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ControlsModel.hpp"
#include "PageSettings.hpp"

namespace WeatherMapOverlay {

static constexpr int EUMET_LAYER_COUNT =
  PageLayout::RADAR_PRODUCT_COUNT + PageLayout::SATELLITE_LAYER_COUNT;

/** Step through OPERA products followed by EUMETView layers, wrapping. */
constexpr int
StepEumetLayerIndex(int current, int delta) noexcept
{
  if (current < 0 || current >= EUMET_LAYER_COUNT)
    current = 0;

  int next = (current + delta % EUMET_LAYER_COUNT) % EUMET_LAYER_COUNT;
  if (next < 0)
    next += EUMET_LAYER_COUNT;
  return next;
}

/** Bottom weather controls for the per-page EUMET layer selection. */
class EumetControlsModel final : public ControlsModel {
  PageLayout::Overlay overlay;

  bool SelectLayer(int value) noexcept;
  void ActivateLayer(const PageLayout &page) noexcept;

public:
  explicit EumetControlsModel(PageLayout::Overlay _overlay) noexcept
    :overlay(_overlay) {}

  void FormatPrimaryLabel(StaticString<64> &text) const noexcept override;
  void FormatSecondaryLabel(StaticString<64> &text) const noexcept override;

  [[nodiscard]] bool HasPrimaryData() const noexcept override;
  [[nodiscard]] bool IsPrimaryEnabled() const noexcept override;
  [[nodiscard]] bool HasSecondaryData() const noexcept override;

  [[nodiscard]] bool StepPrimary(int delta) noexcept override;
  [[nodiscard]] bool StepSecondary(int delta) noexcept override;

  [[nodiscard]]
  bool SupportsPrimaryAxis() const noexcept override {
    return false;
  }

  [[nodiscard]]
  bool SupportsPrimaryAutoAdvance() const noexcept override {
    return false;
  }

  [[nodiscard]] bool GetPrimaryAutoAdvance() const noexcept override;
  void SetPrimaryAutoAdvance(bool auto_advance) noexcept override;
  void ApplyPrimaryAutoAdvance() noexcept override;

  [[nodiscard]]
  PrimaryLabelAction GetPrimaryLabelAction() const noexcept override;

  [[nodiscard]]
  SecondaryLabelAction GetSecondaryLabelAction() const noexcept override;

  [[nodiscard]]
  SecondaryPickerResult OpenSecondaryPicker() noexcept override;

  void RefreshOverlay() noexcept override;
};

} // namespace WeatherMapOverlay
