// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SkySightControlsModel.hpp"

#include "DataGlobals.hpp"
#include "PageActions.hpp"
#include "Language/Language.hpp"
#include "Weather/SkySight/FieldControls.hpp"
#include "Weather/SkySight/SkySightClient.hpp"
#include <chrono>

namespace WeatherMapOverlay {

SkySightControlsModel::SkySightControlsModel(
  std::shared_ptr<SkySightClient> _skysight) noexcept
  :skysight(std::move(_skysight)) {}

void
SkySightControlsModel::OnShow() noexcept
{
  SkySight::ApplyCursorFromPageLayout(PageActions::GetCurrentLayout());
  countdown_timer.Schedule(std::chrono::seconds{1});
}

void
SkySightControlsModel::OnHide() noexcept
{
  countdown_timer.Cancel();
  shown_primary_label.clear();
}

const SkySight::Layer *
SkySightControlsModel::GetLayer() const noexcept
{
  const auto &page = PageActions::GetCurrentLayout();
  return skysight != nullptr && page.UsesSkySightOverlay()
    ? skysight->GetSelectedLayer(page.skysight_overlay.c_str())
    : nullptr;
}

void
SkySightControlsModel::FormatPrimaryLabel(StaticString<64> &text) const noexcept
{
  const auto *layer = GetLayer();

  /* a notice about the network takes the place of the forecast time
     only while there is no time to show.  In the air, without a
     network, the pilot still has to see which time of day is on the
     map, and the requests that fail there fail all the time. */
  const bool has_time = layer != nullptr && !layer->SupportsLiveTiles() &&
    !layer->frames.empty();

  if (skysight != nullptr && !has_time) {
    if (skysight->IsThrottled()) {
      text.Format(_("Download limit: retry in %u s"),
                  unsigned(skysight->GetThrottleRemainingSeconds()));
      return;
    }

    const auto retry = skysight->GetForecastRetryRemainingSeconds();
    if (retry > 0) {
      text.Format(_("Retry download in %u s"), unsigned(retry));
      return;
    }
  }

  SkySight::FormatTimeLabelForPage(text, PageActions::GetCurrentLayout());
  if (layer != nullptr && layer->SupportsLiveTiles() &&
      skysight->IsLiveViewUpdating(layer->id))
    text = C_("Status", "Live (updating...)");
}

void
SkySightControlsModel::FormatSecondaryLabel(StaticString<64> &text) const noexcept
{
  SkySight::FormatLayerLabelForPage(text, PageActions::GetCurrentLayout());
}

bool
SkySightControlsModel::HasPrimaryData() const noexcept
{
  return SkySight::HasSelectedTimeData();
}

bool
SkySightControlsModel::IsPrimaryEnabled() const noexcept
{
  return SkySight::IsTimeSelectable();
}

bool
SkySightControlsModel::HasSecondaryData() const noexcept
{
  return SkySight::HasSelectedLayer();
}

bool
SkySightControlsModel::StepPrimary(int delta) noexcept
{
  return SkySight::StepTime(delta);
}

bool
SkySightControlsModel::StepSecondary(int delta) noexcept
{
  return SkySight::StepLayer(delta);
}

void
SkySightControlsModel::UpdateCountdownLabel() noexcept
{
  StaticString<64> label;
  FormatPrimaryLabel(label);
  if (label == shown_primary_label)
    return;

  shown_primary_label = label;
  Notify(ControlsUpdate::LABELS);
}

bool
SkySightControlsModel::GetPrimaryAutoAdvance() const noexcept
{
  return SkySight::GetTimeAutoAdvance();
}

void
SkySightControlsModel::SetPrimaryAutoAdvance(bool auto_advance) noexcept
{
  SkySight::SetTimeAutoAdvance(auto_advance);
}

void
SkySightControlsModel::ApplyPrimaryAutoAdvance() noexcept
{
  SkySight::ApplyAutoAdvanceTime();
}

void
SkySightControlsModel::EnablePrimaryAutoFromInput() noexcept
{
  SkySight::EnableTimeAutoFromInput();
  NotifyOverlay();
}

PrimaryLabelAction
SkySightControlsModel::GetPrimaryLabelAction() const noexcept
{
  if (!SkySight::HasSelectedLayer())
    return PrimaryLabelAction::OPEN_SETUP;
  return SkySight::IsTimeSelectable()
    ? PrimaryLabelAction::OPEN_PICKER
    : PrimaryLabelAction::NONE;
}

SecondaryLabelAction
SkySightControlsModel::GetSecondaryLabelAction() const noexcept
{
  return SecondaryLabelAction::OPEN_PICKER;
}

void
SkySightControlsModel::OpenPrimaryPicker() noexcept
{
  SkySight::OpenTimePicker();
  NotifyOverlay();
}

SecondaryPickerResult
SkySightControlsModel::OpenSecondaryPicker() noexcept
{
  return HandleSecondaryFieldPicker(SkySight::OpenLayerPicker(true), [this] {
    Notify(ControlsUpdate::OVERLAY);
  });
}

void
SkySightControlsModel::ResumePrimaryAuto() noexcept
{
  if (GetPrimaryAutoAdvance())
    return;

  SetPrimaryAutoAdvance(true);
  Notify(ControlsUpdate::OVERLAY);
}

bool
SkySightControlsModel::HasLevelAxis() const noexcept
{
  return SkySight::HasLevels();
}

void
SkySightControlsModel::FormatLevelLabel(StaticString<64> &text) const noexcept
{
  SkySight::FormatLevelLabel(text);
}

bool
SkySightControlsModel::StepLevel(int delta) noexcept
{
  return SkySight::StepLevel(delta);
}

void
SkySightControlsModel::ResumeLevelAuto() noexcept
{
  SkySight::ResumeLevelAuto();
}

void
SkySightControlsModel::RefreshOverlay() noexcept
{
}

} // namespace WeatherMapOverlay
