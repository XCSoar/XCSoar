// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Weather/MapOverlay/PagePlacement.hpp"
#include "Weather/MapOverlay/EumetControlsModel.hpp"
#include "Weather/EUMET/Provider.hpp"
#include "InfoBoxes/InfoBoxSettings.hpp"
#include "PageSettings.hpp"
#include "TestUtil.hpp"

#include <cstring>

using namespace WeatherMapOverlay;

static void
TestApplyToCurrentPage()
{
  PageSettings settings;
  settings.SetDefaults();

  ok1(ApplyWeatherOverlayToPage(settings, 0, PageLayout::Overlay::RASP, 3));

  const auto &page = settings.pages[0];
  ok1(page.overlay == PageLayout::Overlay::RASP);
  ok1(page.bottom == PageLayout::Bottom::WEATHER_CONTROLS);
  ok1(page.main == PageLayout::Main::MAP);
  ok1(page.rasp_field == 3);
}

static void
TestAddNewOverlayPageFromNonMapSource()
{
  PageSettings settings;
  settings.SetDefaults();
  settings.pages[0].main = PageLayout::Main::FLARM_RADAR;
  settings.pages[0].overlay = PageLayout::Overlay::NONE;
  settings.pages[0].bottom = PageLayout::Bottom::NOTHING;
  settings.pages[0].Normalise();

  unsigned new_page_index = 0;
  const auto result = AddWeatherOverlayPage(settings,
                                            PageLayout::Overlay::XCTHERM,
                                            new_page_index);
  ok1(result == AddPageResult::SUCCESS);
  ok1(new_page_index == 2);
  ok1(settings.n_pages == 3);

  const auto &page = settings.pages[new_page_index];
  ok1(page.main == PageLayout::Main::MAP);
  ok1(page.infobox_config.enabled);
  ok1(page.overlay == PageLayout::Overlay::XCTHERM);
  ok1(page.bottom == PageLayout::Bottom::WEATHER_CONTROLS);
  ok1(page.xctherm_layer == PageLayout::XCTHERM_LAYER_AUTO);
  ok1(page.xctherm_time == PageLayout::XCTHERM_TIME_AUTO);
}

static void
TestReplaceCurrentOverlay()
{
  PageSettings settings;
  settings.SetDefaults();
  settings.pages[0].overlay = PageLayout::Overlay::EDL;
  settings.pages[0].bottom = PageLayout::Bottom::WEATHER_CONTROLS;
  settings.pages[0].Normalise();

  settings.pages[0].edl_isobar = 70000;
  settings.pages[0].edl_time = 500000;
  settings.pages[0].rasp_time = 15 * 60;
  settings.pages[0].xctherm_layer = 3;
  settings.pages[0].xctherm_time = 14;
  ok1(ApplyWeatherOverlayToPage(settings, 0, PageLayout::Overlay::RASP, 1));
  ok1(settings.pages[0].overlay == PageLayout::Overlay::RASP);
  ok1(settings.pages[0].rasp_field == 1);
  ok1(settings.pages[0].rasp_time == 15 * 60);
  ok1(settings.pages[0].edl_isobar == 0);
  ok1(settings.pages[0].edl_time == PageLayout::EDL_TIME_AUTO);
  ok1(settings.pages[0].xctherm_layer ==
      PageLayout::XCTHERM_LAYER_AUTO);
  ok1(settings.pages[0].xctherm_time ==
      PageLayout::XCTHERM_TIME_AUTO);
  ok1(settings.pages[0].bottom == PageLayout::Bottom::WEATHER_CONTROLS);

  ok1(ApplyWeatherOverlayToPage(settings, 0, PageLayout::Overlay::EDL));
  ok1(settings.pages[0].rasp_time == PageLayout::RASP_TIME_AUTO);
  ok1(settings.pages[0].edl_time == PageLayout::EDL_TIME_AUTO);
}

static void
TestPageLimitGuard()
{
  PageSettings settings;
  settings.SetDefaults();
  settings.n_pages = PageSettings::MAX_PAGES;
  for (unsigned i = 0; i < settings.n_pages; ++i)
    settings.pages[i] = PageLayout::Default();

  unsigned new_page_index = 0;
  const auto result = AddWeatherOverlayPage(settings,
                                            PageLayout::Overlay::EDL,
                                            new_page_index);
  ok1(result == AddPageResult::PAGE_LIMIT_REACHED);
}

static void
TestApplySkySightOverlay()
{
  PageSettings settings;
  settings.SetDefaults();

  ok1(ApplyWeatherOverlayToPage(settings, 0, PageLayout::Overlay::SKYSIGHT,
                                -1, "wind_925"));
  ok1(settings.pages[0].overlay == PageLayout::Overlay::SKYSIGHT);
  ok1(settings.pages[0].skysight_overlay == "wind_925");
  ok1(settings.pages[0].skysight_time == PageLayout::SKYSIGHT_TIME_AUTO);
  ok1(settings.pages[0].bottom == PageLayout::Bottom::WEATHER_CONTROLS);
  ok1(settings.pages[0].rasp_field == -1);
}

static void
TestReplaceSkySightPageLayer()
{
  PageSettings settings;
  settings.SetDefaults();

  ok1(!ApplyWeatherOverlayToPage(settings, settings.n_pages,
                                 PageLayout::Overlay::SKYSIGHT,
                                 -1, "thermal"));
  ok1(ApplyWeatherOverlayToPage(settings, 0,
                                PageLayout::Overlay::SKYSIGHT,
                                -1, "wind"));
  ok1(ApplyWeatherOverlayToPage(settings, 0,
                                PageLayout::Overlay::SKYSIGHT,
                                -1, "thermal"));
  ok1(settings.pages[0].skysight_overlay == "thermal");
  ok1(settings.pages[0].skysight_time == PageLayout::SKYSIGHT_TIME_AUTO);
}

static void
TestNormaliseCursorValues()
{
  auto page = PageLayout::Default();
  page.overlay = PageLayout::Overlay::XCTHERM;
  page.xctherm_layer = -2;
  page.xctherm_time = 24;
  page.Normalise();
  ok1(page.xctherm_layer == PageLayout::XCTHERM_LAYER_AUTO);
  ok1(page.xctherm_time == PageLayout::XCTHERM_TIME_AUTO);

  page.overlay = PageLayout::Overlay::EDL;
  page.edl_time = -3;
  page.Normalise();
  ok1(page.edl_time == PageLayout::EDL_TIME_AUTO);

  page.edl_time = PageLayout::EDL_TIME_NOW;
  page.edl_isobar = 70000;
  page.Normalise();
  ok1(page.edl_time == PageLayout::EDL_TIME_NOW);
  ok1(page.edl_isobar == 70000);

  page.overlay = PageLayout::Overlay::RASP;
  page.rasp_time = PageLayout::RASP_TIME_NOW;
  page.edl_time = 12345;
  page.edl_isobar = 70000;
  page.xctherm_layer = 2;
  page.xctherm_time = 10;
  page.Normalise();
  ok1(page.rasp_time == PageLayout::RASP_TIME_NOW);
  ok1(page.edl_time == PageLayout::EDL_TIME_AUTO);
  ok1(page.edl_isobar == 0);
  ok1(page.xctherm_layer == PageLayout::XCTHERM_LAYER_AUTO);
  ok1(page.xctherm_time == PageLayout::XCTHERM_TIME_AUTO);
}

static void
TestXCThermManualCursorDefaultsOnAdd()
{
  PageSettings settings;
  settings.SetDefaults();

  unsigned new_page_index = 0;
  ok1(AddWeatherOverlayPage(settings, PageLayout::Overlay::XCTHERM,
                            new_page_index) == AddPageResult::SUCCESS);
  const auto &page = settings.pages[new_page_index];
  ok1(page.xctherm_layer == PageLayout::XCTHERM_LAYER_AUTO);
  ok1(page.xctherm_time == PageLayout::XCTHERM_TIME_AUTO);

  ok1(ApplyWeatherOverlayToPage(settings, 0, PageLayout::Overlay::EDL));
  ok1(settings.pages[0].edl_time == PageLayout::EDL_TIME_AUTO);
  ok1(settings.pages[0].edl_isobar == 0);
}

static void
TestAddPageFromDraftCopiesCursors()
{
  PageSettings settings;
  settings.SetDefaults();

  PageLayout draft = PageLayout::Default();
  ApplyWeatherOverlayToLayout(draft, PageLayout::Overlay::RASP, 4);
  draft.rasp_time = 12 * 60;

  unsigned new_page_index = 0;
  ok1(AddWeatherOverlayPageFromDraft(settings, draft, new_page_index) ==
      AddPageResult::SUCCESS);
  ok1(settings.pages[new_page_index].rasp_field == 4);
  ok1(settings.pages[new_page_index].rasp_time == 12 * 60);

  draft = PageLayout::Default();
  ApplyWeatherOverlayToLayout(draft, PageLayout::Overlay::EDL);
  draft.edl_time = 500000;
  draft.edl_isobar = 70000;
  ok1(AddWeatherOverlayPageFromDraft(settings, draft, new_page_index) ==
      AddPageResult::SUCCESS);
  ok1(settings.pages[new_page_index].edl_time == 500000);
  ok1(settings.pages[new_page_index].edl_isobar == 70000);

  draft = PageLayout::Default();
  ApplyWeatherOverlayToLayout(draft, PageLayout::Overlay::XCTHERM);
  draft.xctherm_layer = 2;
  draft.xctherm_time = 15;
  ok1(AddWeatherOverlayPageFromDraft(settings, draft, new_page_index) ==
      AddPageResult::SUCCESS);
  ok1(settings.pages[new_page_index].xctherm_layer == 2);
  ok1(settings.pages[new_page_index].xctherm_time == 15);

  draft = PageLayout::Default();
  ApplyWeatherOverlayToLayout(draft, PageLayout::Overlay::SKYSIGHT,
                              -1, "wind_925");
  draft.skysight_time = 1785542400;
  ok1(AddWeatherOverlayPageFromDraft(settings, draft, new_page_index) ==
      AddPageResult::SUCCESS);
  ok1(settings.pages[new_page_index].skysight_overlay == "wind_925");
  ok1(settings.pages[new_page_index].skysight_time == 1785542400);

  draft = PageLayout::Default();
  ApplyWeatherOverlayToLayout(draft, PageLayout::Overlay::EUMET);
  draft.eumet_layer = 2;
  ok1(AddWeatherOverlayPageFromDraft(settings, draft, new_page_index) ==
      AddPageResult::SUCCESS);
  ok1(settings.pages[new_page_index].eumet_layer == 2);

  draft = PageLayout::Default();
  ApplyWeatherOverlayToLayout(draft, PageLayout::Overlay::EUMET);
  draft.eumet_layer = PageLayout::RADAR_PRODUCT_COUNT + 4;
  ok1(AddWeatherOverlayPageFromDraft(settings, draft, new_page_index) ==
      AddPageResult::SUCCESS);
  ok1(settings.pages[new_page_index].eumet_layer ==
      PageLayout::RADAR_PRODUCT_COUNT + 4);
}

static void
TestEumetLayerStepping()
{
  ok1(EUMET_LAYER_COUNT == 9);
  ok1(StepEumetLayerIndex(2, 1) == 3);
  ok1(StepEumetLayerIndex(8, 1) == 0);
  ok1(StepEumetLayerIndex(0, -1) == 8);
  ok1(StepEumetLayerIndex(3, -1) == 2);
  ok1(StepEumetLayerIndex(-4, 1) == 1);
  ok1(StepEumetLayerIndex(99, -1) == 8);
  ok1(StepEumetLayerIndex(5, EUMET_LAYER_COUNT) == 5);
}

static void
TestEumetLayerMetadata()
{
  ok1(EUMET::IsRadarLayer(0));
  ok1(EUMET::IsRadarLayer(PageLayout::RADAR_PRODUCT_COUNT - 1));
  ok1(!EUMET::IsRadarLayer(PageLayout::RADAR_PRODUCT_COUNT));
  ok1(EUMET::IsSatelliteLayer(PageLayout::RADAR_PRODUCT_COUNT));
  ok1(EUMET::GetSatelliteLayer(PageLayout::RADAR_PRODUCT_COUNT + 4) == 4);
  ok1(EUMET::IsValidLayer(PageLayout::EUMET_LAYER_COUNT - 1));
  ok1(!EUMET::IsValidLayer(-1));
  ok1(!EUMET::IsValidLayer(PageLayout::EUMET_LAYER_COUNT));
}

static void
TestEumetWeatherControls()
{
  auto page = PageLayout::Default();
  page.overlay = PageLayout::Overlay::EUMET;
  page.bottom = PageLayout::Bottom::WEATHER_CONTROLS;
  page.Normalise();
  ok1(page.UsesWeatherOverlay());
  ok1(!page.UsesExclusiveWeatherOverlay());
  ok1(page.UsesSuspendableOverlay());
  ok1(page.bottom == PageLayout::Bottom::WEATHER_CONTROLS);

  page.eumet_layer = PageLayout::RADAR_PRODUCT_COUNT + 4;
  page.Normalise();
  ok1(page.UsesWeatherOverlay());
  ok1(!page.UsesExclusiveWeatherOverlay());
  ok1(page.bottom == PageLayout::Bottom::WEATHER_CONTROLS);
  ok1(page.eumet_layer == PageLayout::RADAR_PRODUCT_COUNT + 4);

  page.eumet_layer = 99;
  page.Normalise();
  ok1(page.eumet_layer == PageLayout::EUMET_LAYER_DEFAULT);
}

static void
TestEumetPagesKeepTheirLayers()
{
  PageSettings settings;
  settings.SetDefaults();
  settings.n_pages = 4;
  for (unsigned i = 0; i < settings.n_pages; ++i)
    settings.pages[i] = PageLayout::Default();

  settings.pages[1].overlay = PageLayout::Overlay::EUMET;
  settings.pages[1].eumet_layer = PageLayout::RADAR_PRODUCT_COUNT + 4;
  settings.pages[1].bottom = PageLayout::Bottom::WEATHER_CONTROLS;
  settings.pages[2].overlay = PageLayout::Overlay::EUMET;
  settings.pages[2].eumet_layer = 1;
  settings.pages[2].bottom = PageLayout::Bottom::WEATHER_CONTROLS;
  settings.pages[3].overlay = PageLayout::Overlay::RASP;
  settings.pages[3].bottom = PageLayout::Bottom::WEATHER_CONTROLS;
  for (unsigned i = 1; i < settings.n_pages; ++i)
    settings.pages[i].Normalise();

  ok1(EnsureWeatherOverlayOnPage(settings, 0, PageLayout::Overlay::EUMET));
  ok1(settings.pages[0].bottom == PageLayout::Bottom::WEATHER_CONTROLS);
  ok1(settings.pages[1].overlay == PageLayout::Overlay::EUMET);
  ok1(settings.pages[1].eumet_layer ==
      PageLayout::RADAR_PRODUCT_COUNT + 4);
  ok1(settings.pages[2].overlay == PageLayout::Overlay::EUMET);
  ok1(settings.pages[2].eumet_layer == 1);
  ok1(settings.pages[3].overlay == PageLayout::Overlay::NONE);
  ok1(settings.pages[3].bottom == PageLayout::Bottom::NOTHING);
}

static void
TestEumetApplyKeepsControls()
{
  PageSettings settings;
  settings.SetDefaults();

  ok1(ApplyWeatherOverlayToPage(settings, 0, PageLayout::Overlay::EUMET));
  ok1(settings.pages[0].bottom == PageLayout::Bottom::WEATHER_CONTROLS);
  ok1(ApplyWeatherOverlayToPage(settings, 0,
                                PageLayout::Overlay::EUMET));
  ok1(settings.pages[0].bottom == PageLayout::Bottom::WEATHER_CONTROLS);
}

static void
TestMakeTitleKeepsPrefixInSmallBuffer()
{
  PageLayout page = PageLayout::Default();
  page.infobox_config.auto_switch = false;
  page.infobox_config.panel = 0;

  InfoBoxSettings info_boxes{};
  info_boxes.panels[0].name = "CustomPanelNameIsLong";

  /* shorter than "Map and InfoBoxes" plus that panel name */
  char narrow[24];
  const char *title = page.MakeTitle(info_boxes, narrow, nullptr, false);
  ok1(strncmp(title, "Map and InfoBoxes", 17) == 0);

  char wide[80];
  const char *full = page.MakeTitle(info_boxes, wide, nullptr, false);
  ok1(strstr(full, "CustomPanelNameIsLong") != nullptr);
}

int
main()
{
  plan_tests(72 + 8 + 9 + 8 + 4 + 8);

  TestApplyToCurrentPage();
  TestAddNewOverlayPageFromNonMapSource();
  TestReplaceCurrentOverlay();
  TestApplySkySightOverlay();
  TestReplaceSkySightPageLayer();
  TestPageLimitGuard();
  TestNormaliseCursorValues();
  TestXCThermManualCursorDefaultsOnAdd();
  TestAddPageFromDraftCopiesCursors();
  TestEumetLayerStepping();
  TestEumetLayerMetadata();
  TestEumetWeatherControls();
  TestEumetPagesKeepTheirLayers();
  TestEumetApplyKeepsControls();
  TestMakeTitleKeepsPrefixInSmallBuffer();

  return exit_status();
}
