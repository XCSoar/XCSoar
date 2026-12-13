// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ControlsWidget.hpp"

#include "ActionInterface.hpp"
#include "CursorBarLabels.hpp"
#include "InputEventMisc.hpp"
#include "Interface.hpp"
#include "MainWindow.hpp"
#include "WeatherSetupDialog.hpp"

#include <cassert>
#include <utility>

namespace WeatherMapOverlay {

void
RefreshControlsLabels() noexcept
{
  if (CommonInterface::main_window == nullptr)
    return;

  auto *controls = dynamic_cast<ControlsWidget *>(
    CommonInterface::main_window->GetBottomWidget());
  if (controls != nullptr)
    controls->RefreshLabels();
}

void
NotifyLiveCursorChange() noexcept
{
  ActionInterface::SendUIState(true);
  RefreshControlsLabels();
}

ControlsWidget::ControlsWidget(std::unique_ptr<ControlsModel> _model) noexcept
  :CursorBarWidget(_model->SupportsLevelAxis() ? 3 : 2),
   model(std::move(_model)),
   level_row(model->SupportsLevelAxis())
{
  assert(model != nullptr);

  model->SetNotify([this](ControlsUpdate update) {
    ApplyUpdate(update);
  });

  SetStepCallback([this](unsigned row, int delta) {
    if (row == PrimaryRow())
      OnStepPrimary(delta);
    else if (row == SecondaryRow())
      OnStepSecondary(delta);
    else
      OnStepLevel(delta);
  });

  SetLabelClickCallback([this](unsigned row) {
    if (row == PrimaryRow())
      OnPrimaryLabelClick();
    else if (row == SecondaryRow())
      OnSecondaryLabelClick();
    else {
      model->ResumeLevelAuto();
      UpdateLabels();
    }
  });
}

ControlsWidget::~ControlsWidget() noexcept
{
  UnregisterBlackboard();
  model->SetNotify({});
}

void
ControlsWidget::RegisterBlackboard() noexcept
{
  blackboard_listener.Register(CommonInterface::GetLiveBlackboard(),
                               *this);
}

void
ControlsWidget::UnregisterBlackboard() noexcept
{
  blackboard_listener.Reset();
}

void
ControlsWidget::UpdateLabels() noexcept
{
  if (level_row) {
    const bool has_level = model->HasLevelAxis();
    if (SetHiddenRows(has_level ? 0 : 1) &&
        CommonInterface::main_window != nullptr)
      /* the bar has grown or shrunk by a row */
      CommonInterface::main_window->OnBottomWidgetResized();

    StaticString<64> level_text;
    model->FormatLevelLabel(level_text);
    SetRowText(LEVEL_ROW, level_text, has_level);
  }

  StaticString<64> primary_text;
  model->FormatPrimaryLabel(primary_text);
  SetRowText(PrimaryRow(), primary_text, model->HasPrimaryData());
  SetRowEnabled(PrimaryRow(), model->IsPrimaryEnabled());

  StaticString<64> secondary_text;
  model->FormatSecondaryLabel(secondary_text);
  SetRowText(SecondaryRow(), secondary_text, model->HasSecondaryData());
}

void
ControlsWidget::RefreshOverlay() noexcept
{
  UpdateLabels();
  model->RefreshOverlay();
  ActionInterface::SendUIState(true);
}

void
ControlsWidget::ApplyUpdate(ControlsUpdate update) noexcept
{
  switch (update) {
  case ControlsUpdate::NONE:
    break;

  case ControlsUpdate::LABELS:
    UpdateLabels();
    ActionInterface::SendUIState(false);
    break;

  case ControlsUpdate::OVERLAY:
    RefreshOverlay();
    break;
  }
}

void
ControlsWidget::OnStepPrimary(int delta) noexcept
{
  if (model->StepPrimary(delta))
    RefreshOverlay();
  else
    UpdateLabels();
}

void
ControlsWidget::OnStepSecondary(int delta) noexcept
{
  if (model->StepSecondary(delta))
    RefreshOverlay();
  else
    UpdateLabels();
}

void
ControlsWidget::OnStepLevel(int delta) noexcept
{
  (void)model->StepLevel(delta);
  UpdateLabels();
}

void
ControlsWidget::OnPrimaryLabelClick() noexcept
{
  switch (model->GetPrimaryLabelAction()) {
  case PrimaryLabelAction::OPEN_PICKER:
    model->OpenPrimaryPicker();
    UpdateLabels();
    break;

  case PrimaryLabelAction::RESUME_AUTO:
    if (!model->GetPrimaryAutoAdvance())
      model->ResumePrimaryAuto();
    break;

  case PrimaryLabelAction::OPEN_SETUP:
    /* May destroy this — return immediately after. */
    ShowWeatherSetupDialog();
    return;

  case PrimaryLabelAction::NONE:
    break;
  }
}

void
ControlsWidget::OnSecondaryLabelClick() noexcept
{
  switch (model->GetSecondaryLabelAction()) {
  case SecondaryLabelAction::OPEN_PICKER:
    OpenSecondaryPicker();
    break;

  case SecondaryLabelAction::NONE:
    break;
  }
}

void
ControlsWidget::OpenSecondaryPicker() noexcept
{
  const auto result = model->OpenSecondaryPicker();
  if (result == SecondaryPickerResult::OPEN_SETUP) {
    /* Weather Setup may replace the bottom widget (destroying this). Do
       not touch members after ShowWeatherSetupDialog returns. */
    ShowWeatherSetupDialog();
    return;
  }

  RefreshOverlay();
}

void
ControlsWidget::HandleWeatherOverlayInput(const char *misc) noexcept
{
  if (misc == nullptr || *misc == '\0')
    return;

  switch (ParseOverlayInputAction(misc)) {
  case OverlayInputAction::TIME_PICKER:
    OnPrimaryLabelClick();
    break;

  case OverlayInputAction::TIME_PLUS:
    OnStepPrimary(+1);
    break;

  case OverlayInputAction::TIME_MINUS:
    OnStepPrimary(-1);
    break;

  case OverlayInputAction::ALTITUDE_PLUS:
    OnStepSecondary(+1);
    break;

  case OverlayInputAction::ALTITUDE_MINUS:
    OnStepSecondary(-1);
    break;

  case OverlayInputAction::FIELD_PICKER:
    OpenSecondaryPicker();
    break;

  case OverlayInputAction::SETUP:
    /* May destroy this — return immediately after. */
    ShowWeatherSetupDialog();
    return;

  case OverlayInputAction::TIME_AUTO_TOGGLE:
    if (model->GetPrimaryAutoAdvance()) {
      model->SetPrimaryAutoAdvance(false);
      UpdateLabels();
    } else {
      model->EnablePrimaryAutoFromInput();
    }
    break;

  case OverlayInputAction::TIME_AUTO_ON:
    model->EnablePrimaryAutoFromInput();
    break;

  case OverlayInputAction::TIME_AUTO_OFF:
    model->SetPrimaryAutoAdvance(false);
    UpdateLabels();
    break;

  case OverlayInputAction::TIME_AUTO_SHOW:
    ShowAutoTimeStatusMessage(model->GetPrimaryAutoAdvance());
    break;

  case OverlayInputAction::ALTITUDE_AUTO_TOGGLE:
    if (!model->SupportsSecondaryAutoAdvance()) {
      if (model->GetPrimaryAutoAdvance()) {
        model->SetPrimaryAutoAdvance(false);
        UpdateLabels();
      } else {
        model->EnablePrimaryAutoFromInput();
      }
      break;
    }
    model->SetSecondaryAutoAdvance(!model->GetSecondaryAutoAdvance());
    if (model->GetSecondaryAutoAdvance())
      model->ApplySecondaryAutoAdvance();
    RefreshOverlay();
    break;

  case OverlayInputAction::ALTITUDE_AUTO_ON:
    if (!model->SupportsSecondaryAutoAdvance())
      break;
    model->SetSecondaryAutoAdvance(true);
    model->ApplySecondaryAutoAdvance();
    RefreshOverlay();
    break;

  case OverlayInputAction::ALTITUDE_AUTO_OFF:
    if (!model->SupportsSecondaryAutoAdvance())
      break;
    model->SetSecondaryAutoAdvance(false);
    UpdateLabels();
    break;

  case OverlayInputAction::ALTITUDE_AUTO_SHOW:
    if (!model->SupportsSecondaryAutoAdvance())
      break;
    ShowAutoAltitudeStatusMessage(model->GetSecondaryAutoAdvance());
    break;

  case OverlayInputAction::NONE:
    break;
  }
}

void
ControlsWidget::Prepare(ContainerWindow &parent,
                        const PixelRect &rc) noexcept
{
  if (level_row)
    /* the caller asks for the height of the bar next */
    SetHiddenRows(model->HasLevelAxis() ? 0 : 1);

  CursorBarWidget::Prepare(parent, rc);
}

void
ControlsWidget::Unprepare() noexcept
{
  model->OnHide();
  UnregisterBlackboard();
  CursorBarWidget::Unprepare();
}

void
ControlsWidget::Show(const PixelRect &rc) noexcept
{
  model->OnShow();

  CursorBarWidget::Show(rc);
  UpdateLabels();
  RegisterBlackboard();
}

void
ControlsWidget::Hide() noexcept
{
  model->OnHide();
  UnregisterBlackboard();
  CursorBarWidget::Hide();
}

void
ControlsWidget::OnGPSUpdate(const MoreData &basic)
{
  model->OnGPSUpdate(basic);
}

} // namespace WeatherMapOverlay
