// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "EumetControlsModel.hpp"

#include "Dialogs/ComboPicker.hpp"
#include "Form/DataField/Enum.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "PageActions.hpp"
#include "UIState.hpp"
#include "Weather/EUMETView/Satellite.hpp"
#include "Weather/EUMETView/SatellitePageOverlay.hpp"
#include "Weather/MapOverlay/PageCursor.hpp"
#include "Weather/OPERA/Radar.hpp"
#include "Weather/OPERA/RadarPageOverlay.hpp"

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
  if (page.UsesRadarOverlay())
    return page.radar_product;
  if (page.UsesSatelliteOverlay())
    return PageLayout::RADAR_PRODUCT_COUNT + page.satellite_layer;
  return 0;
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
  if (page.UsesRadarOverlay()) {
    const auto &product = OPERA::GetProduct(unsigned(page.radar_product));
    text.Format("%s: %s", _("Radar"), gettext(product.label));
  } else if (page.UsesSatelliteOverlay()) {
    const auto &layer = EUMETView::GetLayer(page.satellite_layer);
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
  const auto &page = PageActions::GetCurrentLayout();
  return page.UsesRadarOverlay() || page.UsesSatelliteOverlay();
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
  if (value < 0 || value >= EUMET_LAYER_COUNT)
    return false;

  const auto &current = PageActions::GetCurrentLayout();
  const auto current_overlay = current.overlay;
  if (current_overlay != PageLayout::Overlay::RADAR &&
      current_overlay != PageLayout::Overlay::SATELLITE)
    return false;

  const auto new_overlay = value < PageLayout::RADAR_PRODUCT_COUNT
    ? PageLayout::Overlay::RADAR
    : PageLayout::Overlay::SATELLITE;
  const int index = new_overlay == PageLayout::Overlay::RADAR
    ? value
    : value - PageLayout::RADAR_PRODUCT_COUNT;
  const unsigned page_index =
    CommonInterface::GetUIState().pages.current_index;

  return MutateOverlayPage(page_index, current_overlay,
                           [new_overlay, index](PageLayout &page) noexcept {
    if (page.overlay == new_overlay) {
      if (new_overlay == PageLayout::Overlay::RADAR &&
          page.radar_product == index)
        return false;
      if (new_overlay == PageLayout::Overlay::SATELLITE &&
          page.satellite_layer == index)
        return false;
    }

    page.overlay = new_overlay;
    if (new_overlay == PageLayout::Overlay::RADAR)
      page.radar_product = index;
    else
      page.satellite_layer = index;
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
  picker.SetValue(unsigned(current >= 0 && current < EUMET_LAYER_COUNT
                           ? current : 0));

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
  switch (page.overlay) {
  case PageLayout::Overlay::RADAR:
    OPERA::ActivatePageOverlay(
      OPERA::GetProduct(unsigned(page.radar_product)).id);
    break;

  case PageLayout::Overlay::SATELLITE:
    EUMETView::ActivatePageOverlay(page.satellite_layer);
    break;

  case PageLayout::Overlay::NONE:
  case PageLayout::Overlay::RASP:
  case PageLayout::Overlay::EDL:
  case PageLayout::Overlay::XCTHERM:
  case PageLayout::Overlay::SKYSIGHT:
  case PageLayout::Overlay::WEGLIDE:
  case PageLayout::Overlay::MAX:
    break;
  }
}

void
EumetControlsModel::RefreshOverlay() noexcept
{
  const auto &page = PageActions::GetCurrentLayout();
  if (page.overlay != overlay) {
    if (page.overlay != PageLayout::Overlay::RADAR &&
        page.overlay != PageLayout::Overlay::SATELLITE)
      return;

    /* Retire the old family before starting the new one: another input
       event may arrive before the deferred layout replacement. */
    if (overlay == PageLayout::Overlay::RADAR)
      OPERA::DeactivatePageOverlay();
    else if (overlay == PageLayout::Overlay::SATELLITE)
      EUMETView::DeactivatePageOverlay();

    overlay = page.overlay;
    ActivateLayer(page);

    /* LoadLayout() replaces this model.  Defer it until the current
       cursor-bar callback has returned. */
    PageActions::ScheduleUpdate();
    return;
  }

  ActivateLayer(page);
}

} // namespace WeatherMapOverlay
