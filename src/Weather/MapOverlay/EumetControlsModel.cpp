// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "EumetControlsModel.hpp"

#include "Dialogs/ComboPicker.hpp"
#include "Form/DataField/Enum.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "PageActions.hpp"
#include "UIState.hpp"
#include "Weather/EUMET/Provider.hpp"
#include "Weather/EUMETView/Satellite.hpp"
#include "Weather/MapOverlay/PageCursor.hpp"
#include "Weather/OPERA/Radar.hpp"

namespace WeatherMapOverlay {

static_assert(PageLayout::RADAR_PRODUCT_DEFAULT ==
              int(OPERA::DEFAULT_PRODUCT));
static_assert(PageLayout::RADAR_PRODUCT_COUNT == int(OPERA::PRODUCT_COUNT));
static_assert(PageLayout::SATELLITE_LAYER_DEFAULT == EUMETView::DEFAULT_LAYER);
static_assert(PageLayout::SATELLITE_LAYER_COUNT ==
              int(EUMETView::LAYER_COUNT));

namespace {

int
LayerValue(const PageLayout &page) noexcept
{
  return page.UsesEumetOverlay() ? page.eumet_layer
                                 : PageLayout::EUMET_LAYER_DEFAULT;
}

} // namespace

void
EumetControlsModel::FormatPrimaryLabel(StaticString<64> &text) const noexcept
{
  /* these products always follow the newest published frame */
  text = C_("Weather control", "Auto");
}

void
EumetControlsModel::FormatSecondaryLabel(StaticString<64> &text) const noexcept
{
  const auto &page = PageActions::GetCurrentLayout();
  if (page.UsesEumetRadar()) {
    const auto &product = OPERA::GetProduct(
      unsigned(EUMET::GetRadarProduct(page.eumet_layer)));
    text.Format("%s: %s", _("Radar"), gettext(product.label));
  } else if (page.UsesEumetSatellite()) {
    const auto &layer = EUMETView::GetLayer(
      EUMET::GetSatelliteLayer(page.eumet_layer));
    text.Format("%s: %s", _("Satellite"), gettext(layer.label));
  } else {
    text = "EUMET";
  }
}

bool
EumetControlsModel::HasPrimaryData() const noexcept
{
  return true;
}

bool
EumetControlsModel::IsPrimaryEnabled() const noexcept
{
  return false;
}

bool
EumetControlsModel::HasSecondaryData() const noexcept
{
  return PageActions::GetCurrentLayout().UsesEumetOverlay();
}

bool
EumetControlsModel::StepPrimary(int delta) noexcept
{
  (void)delta;
  return false;
}

bool
EumetControlsModel::StepSecondary(int delta) noexcept
{
  if (delta == 0)
    return false;

  const int current = LayerValue(PageActions::GetCurrentLayout());
  return SelectLayer(StepEumetLayerIndex(current, delta));
}

bool
EumetControlsModel::GetPrimaryAutoAdvance() const noexcept
{
  return true;
}

void
EumetControlsModel::SetPrimaryAutoAdvance(bool auto_advance) noexcept
{
  (void)auto_advance;
}

void
EumetControlsModel::ApplyPrimaryAutoAdvance() noexcept
{
}

PrimaryLabelAction
EumetControlsModel::GetPrimaryLabelAction() const noexcept
{
  return PrimaryLabelAction::NONE;
}

SecondaryLabelAction
EumetControlsModel::GetSecondaryLabelAction() const noexcept
{
  return SecondaryLabelAction::OPEN_PICKER;
}

bool
EumetControlsModel::SelectLayer(int value) noexcept
{
  if (!EUMET::IsValidLayer(value))
    return false;

  const auto &current = PageActions::GetCurrentLayout();
  if (!current.UsesEumetOverlay())
    return false;

  const unsigned page_index =
    CommonInterface::GetUIState().pages.current_index;

  return MutateOverlayPage(page_index, PageLayout::Overlay::EUMET,
                           [value](PageLayout &page) noexcept {
    if (page.eumet_layer == value)
      return false;

    page.eumet_layer = value;
    return true;
  });
}

SecondaryPickerResult
EumetControlsModel::OpenSecondaryPicker() noexcept
{
  DataFieldEnum picker;

  const auto products = OPERA::GetProducts();
  for (std::size_t i = 0; i < products.size(); ++i) {
    StaticString<64> label;
    label.Format("%s: %s", _("Radar"), gettext(products[i].label));
    picker.addEnumText(label.c_str(), int(i));
  }

  const auto layers = EUMETView::GetLayers();
  for (std::size_t i = 0; i < layers.size(); ++i) {
    StaticString<64> label;
    label.Format("%s: %s", _("Satellite"), gettext(layers[i].label));
    picker.addEnumText(label.c_str(),
                       PageLayout::RADAR_PRODUCT_COUNT + int(i));
  }

  const int current = LayerValue(PageActions::GetCurrentLayout());
  picker.SetValue(unsigned(EUMET::IsValidLayer(current)
                           ? current : PageLayout::EUMET_LAYER_DEFAULT));

  bool setup = false;
  if (!ComboPicker("EUMET", picker, nullptr, C_("Button", "Setup"),
                   &setup))
    return setup ? SecondaryPickerResult::OPEN_SETUP
                 : SecondaryPickerResult::NONE;

  /* ControlsWidget refreshes after the picker closes, even when the
     selection did not change */
  SelectLayer(int(picker.GetValue()));
  return SecondaryPickerResult::NONE;
}

void
EumetControlsModel::ActivateLayer(const PageLayout &page) noexcept
{
  if (page.UsesEumetOverlay())
    EUMET::ActivatePageOverlay(page.eumet_layer);
}

void
EumetControlsModel::RefreshOverlay() noexcept
{
  const auto &page = PageActions::GetCurrentLayout();
  if (!page.UsesEumetOverlay())
    return;

  const bool changed = page.eumet_layer != layer;
  layer = page.eumet_layer;
  ActivateLayer(page);

  if (changed) {
    /* LoadLayout() replaces this model.  Defer it until the current
       cursor-bar callback has returned. */
    PageActions::ScheduleUpdate();
  }
}

} // namespace WeatherMapOverlay
