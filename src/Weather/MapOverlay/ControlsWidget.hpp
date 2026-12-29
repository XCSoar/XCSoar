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
 * Map-bottom weather cursor bar for weather overlays. Overlay-specific
 * behaviour lives in #ControlsModel.
 */
class ControlsWidget final : public CursorBarWidget,
                             public NullBlackboardListener {
  static constexpr unsigned PRIMARY_ROW = 0;
  static constexpr unsigned SECONDARY_ROW = 1;

  std::unique_ptr<ControlsModel> model;
  BlackboardListenerRegistration blackboard_listener;

  const bool has_primary_row;

  [[nodiscard]] unsigned SecondaryRow() const noexcept {
    return has_primary_row ? SECONDARY_ROW : PRIMARY_ROW;
  }

  void RegisterBlackboard() noexcept;
  void UnregisterBlackboard() noexcept;

  void UpdateLabels() noexcept;
  void RefreshOverlay() noexcept;
  void ApplyUpdate(ControlsUpdate update) noexcept;

  void OnStepPrimary(int delta) noexcept;
  void OnStepSecondary(int delta) noexcept;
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
