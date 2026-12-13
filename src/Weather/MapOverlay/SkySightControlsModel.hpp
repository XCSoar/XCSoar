// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ControlsModel.hpp"

#include "util/StaticString.hxx"
#include "ui/event/PeriodicTimer.hpp"

#include <chrono>
#include <memory>

class SkySightClient;
namespace SkySight {
struct Layer;
}

namespace WeatherMapOverlay {

class SkySightControlsModel final : public ControlsModel {
  std::shared_ptr<SkySightClient> skysight;
  UI::PeriodicTimer countdown_timer{[this]{ UpdateCountdownLabel(); }};

  /**
   * The text of the time row when #countdown_timer last looked at
   * it.
   */
  StaticString<64> shown_primary_label;

public:
  explicit SkySightControlsModel(std::shared_ptr<SkySightClient> _skysight) noexcept;

  void OnShow() noexcept override;
  void OnHide() noexcept override;

  void FormatPrimaryLabel(StaticString<64> &text) const noexcept override;
  void FormatSecondaryLabel(StaticString<64> &text) const noexcept override;

  [[nodiscard]]
  bool HasPrimaryData() const noexcept override;
  [[nodiscard]]
  bool IsPrimaryEnabled() const noexcept override;
  [[nodiscard]]
  bool HasSecondaryData() const noexcept override;

  [[nodiscard]]
  bool StepPrimary(int delta) noexcept override;
  [[nodiscard]]
  bool StepSecondary(int delta) noexcept override;

  [[nodiscard]]
  bool GetPrimaryAutoAdvance() const noexcept override;
  void SetPrimaryAutoAdvance(bool auto_advance) noexcept override;
  void ApplyPrimaryAutoAdvance() noexcept override;
  void EnablePrimaryAutoFromInput() noexcept override;

  [[nodiscard]]
  PrimaryLabelAction GetPrimaryLabelAction() const noexcept override;
  [[nodiscard]]
  SecondaryLabelAction GetSecondaryLabelAction() const noexcept override;
  void OpenPrimaryPicker() noexcept override;
  [[nodiscard]]
  SecondaryPickerResult OpenSecondaryPicker() noexcept override;
  void ResumePrimaryAuto() noexcept override;

  [[nodiscard]]
  bool SupportsLevelAxis() const noexcept override {
    return true;
  }

  [[nodiscard]]
  bool HasLevelAxis() const noexcept override;
  void FormatLevelLabel(StaticString<64> &text) const noexcept override;
  bool StepLevel(int delta) noexcept override;
  void ResumeLevelAuto() noexcept override;

  void RefreshOverlay() noexcept override;

private:
  [[nodiscard]]
  const SkySight::Layer *GetLayer() const noexcept;

  /**
   * Have the labels drawn again when the text of the time row has
   * changed without the pilot's doing: a countdown, or the forecast
   * step that has moved on in automatic mode.
   */
  void UpdateCountdownLabel() noexcept;
};

} // namespace WeatherMapOverlay
