// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Blackboard/BlackboardListener.hpp"
#include "Blackboard/BlackboardListenerRegistration.hpp"
#include "ControlsModel.hpp"
#include "Widget/CursorBarWidget.hpp"

#include <memory>

namespace WeatherMapOverlay {

/**
 * Refresh cursor-bar labels if the bottom weather controls are shown.
 * Call after RASP/EDL/XCTherm data changes outside the controls model
 * (e.g. Info → Weather time picker, download reload).
 */
void
RefreshControlsLabels() noexcept;

/**
 * Send UI state and refresh cursor-bar labels after a live overlay
 * cursor edit. Provider-specific overlay redraw stays with the caller.
 */
void
NotifyLiveCursorChange() noexcept;

/**
 * Map-bottom weather cursor bar for all weather overlays (EDL, RASP,
 * XCTherm). Overlay-specific behaviour lives in #ControlsModel.
 */
class ControlsWidget final : public CursorBarWidget,
                             public NullBlackboardListener {
  /**
   * The row of the level axis (see ControlsModel::HasLevelAxis());
   * the bar has it only if #level_row is set.  It is the first row,
   * above the other two: they stay under the pilot's finger when it
   * comes and goes.
   */
  static constexpr unsigned LEVEL_ROW = 0;

  std::unique_ptr<ControlsModel> model;
  BlackboardListenerRegistration blackboard_listener;

  /** Does the bar have a #LEVEL_ROW? */
  const bool level_row;

  [[nodiscard]] unsigned PrimaryRow() const noexcept {
    return level_row ? LEVEL_ROW + 1 : 0;
  }

  [[nodiscard]] unsigned SecondaryRow() const noexcept {
    return PrimaryRow() + 1;
  }

  void RegisterBlackboard() noexcept;
  void UnregisterBlackboard() noexcept;

  void UpdateLabels() noexcept;
  void RefreshOverlay() noexcept;
  void ApplyUpdate(ControlsUpdate update) noexcept;

  void OnStepPrimary(int delta) noexcept;
  void OnStepSecondary(int delta) noexcept;
  void OnStepLevel(int delta) noexcept;
  void OnPrimaryLabelClick() noexcept;
  void OnSecondaryLabelClick() noexcept;
  void OpenSecondaryPicker() noexcept;

public:
  explicit ControlsWidget(std::unique_ptr<ControlsModel> _model) noexcept;
  ~ControlsWidget() noexcept override;

  ControlsWidget(const ControlsWidget &) = delete;
  ControlsWidget &operator=(const ControlsWidget &) = delete;

  void HandleWeatherOverlayInput(const char *misc) noexcept;

  /** Update centre labels (e.g. after external time/layer changes). */
  void RefreshLabels() noexcept {
    UpdateLabels();
  }

  /* virtual methods from class Widget */
  void Prepare(ContainerWindow &parent,
               const PixelRect &rc) noexcept override;
  void Unprepare() noexcept override;
  void Show(const PixelRect &rc) noexcept override;
  void Hide() noexcept override;

  /* virtual methods from class BlackboardListener */
  void OnGPSUpdate(const MoreData &basic) override;
};

} // namespace WeatherMapOverlay
