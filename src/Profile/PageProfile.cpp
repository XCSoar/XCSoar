// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "PageProfile.hpp"
#include "Keys.hpp"
#include "Map.hpp"
#include "PageSettings.hpp"
#include "InfoBoxes/InfoBoxSettings.hpp"
#include "util/NumberParser.hxx"
#include "util/StaticString.hxx"
#include "util/StringFormat.hpp"

#include <stdio.h>

/**
 * Old enum moved from PageSettings.
 */
enum eTopLayout {
  tlEmpty,
  tlMap,
  tlMapAndInfoBoxes,
};

static void
Load(const ProfileMap &map, PageLayout &_pl, const unsigned page)
{
  char profileKey[32];
  int prefixLen = StringFormat(profileKey, sizeof(profileKey), "Page%u", page);
  if (prefixLen <= 0 || (size_t)prefixLen >= sizeof(profileKey))
    return;

  PageLayout pl = PageLayout::Default();
  strcpy(profileKey + prefixLen, "InfoBoxMode");
  if (!map.Get(profileKey, pl.infobox_config.auto_switch))
    return;
  strcpy(profileKey + prefixLen, "InfoBoxPanel");
  if (!map.Get(profileKey, pl.infobox_config.panel))
    return;

  strcpy(profileKey + prefixLen, "Layout");
  unsigned temp = 0;
  map.Get(profileKey, temp);
  switch (temp) {
  case tlEmpty:
    pl.valid = false;
    break;

  case tlMap:
    pl.infobox_config.enabled = false;
    break;
  }

  if (pl.infobox_config.panel >= InfoBoxSettings::MAX_PANELS)
    return;
  if (page == 0 && !pl.IsDefined())
    return;

  strcpy(profileKey + prefixLen, "Bottom");
  if (!map.GetEnum(profileKey, pl.bottom) ||
      unsigned(pl.bottom) >= unsigned(PageLayout::Bottom::MAX))
    pl.bottom = PageLayout::Bottom::NOTHING;

  strcpy(profileKey + prefixLen, "Main");
  if (!map.GetEnum(profileKey, pl.main) ||
      unsigned(pl.main) >= unsigned(PageLayout::Main::MAX))
    pl.main = PageLayout::Main::MAP;

  strcpy(profileKey + prefixLen, "Overlay");
  unsigned overlay_value = 0;
  if (!map.Get(profileKey, overlay_value) ||
      overlay_value >= unsigned(PageLayout::Overlay::MAX))
    pl.overlay = PageLayout::Overlay::NONE;
  else
    pl.overlay = static_cast<PageLayout::Overlay>(overlay_value);

  strcpy(profileKey + prefixLen, "RaspField");
  map.Get(profileKey, pl.rasp_field);

  strcpy(profileKey + prefixLen, "RaspTime");
  if (!map.Get(profileKey, pl.rasp_time))
    pl.rasp_time = PageLayout::RASP_TIME_AUTO;

  strcpy(profileKey + prefixLen, "EdlTime");
  if (!map.Get(profileKey, pl.edl_time))
    pl.edl_time = PageLayout::EDL_TIME_AUTO;

  strcpy(profileKey + prefixLen, "EdlIsobar");
  map.Get(profileKey, pl.edl_isobar);

  strcpy(profileKey + prefixLen, "XCThermLayer");
  if (!map.Get(profileKey, pl.xctherm_layer))
    pl.xctherm_layer = PageLayout::XCTHERM_LAYER_AUTO;

  strcpy(profileKey + prefixLen, "XCThermTime");
  if (!map.Get(profileKey, pl.xctherm_time))
    pl.xctherm_time = PageLayout::XCTHERM_TIME_AUTO;

  int legacy_radar_product = PageLayout::RADAR_PRODUCT_DEFAULT;
  strcpy(profileKey + prefixLen, "RadarProduct");
  if (!map.Get(profileKey, legacy_radar_product) ||
      legacy_radar_product < 0 ||
      legacy_radar_product >= PageLayout::RADAR_PRODUCT_COUNT)
    legacy_radar_product = PageLayout::RADAR_PRODUCT_DEFAULT;

  int legacy_satellite_layer = PageLayout::SATELLITE_LAYER_DEFAULT;
  strcpy(profileKey + prefixLen, "SatelliteLayer");
  if (!map.Get(profileKey, legacy_satellite_layer) ||
      legacy_satellite_layer < 0 ||
      legacy_satellite_layer >= PageLayout::SATELLITE_LAYER_COUNT)
    legacy_satellite_layer = PageLayout::SATELLITE_LAYER_DEFAULT;

  strcpy(profileKey + prefixLen, "EumetLayer");
  const bool has_eumet_layer = map.Get(profileKey, pl.eumet_layer);
  if (overlay_value == PageLayout::LEGACY_SATELLITE_OVERLAY) {
    pl.overlay = PageLayout::Overlay::EUMET;
    if (!has_eumet_layer)
      pl.eumet_layer = PageLayout::RADAR_PRODUCT_COUNT +
        legacy_satellite_layer;
  } else if (pl.overlay == PageLayout::Overlay::EUMET &&
             !has_eumet_layer) {
    /* Overlay value 5 was RADAR before EUMET became the provider. */
    pl.eumet_layer = legacy_radar_product;
  }

  strcpy(profileKey + prefixLen, "WeGlideLayer");
  if (const char *value = map.Get(profileKey); value != nullptr)
    pl.weglide_layer = value;

  strcpy(profileKey + prefixLen, "WeGlideTime");
  if (const char *value = map.Get(profileKey); value != nullptr) {
    if (!ParseIntegerTo(std::string_view{value}, pl.weglide_time) ||
        pl.weglide_time < PageLayout::WEGLIDE_TIME_AUTO)
      pl.weglide_time = PageLayout::WEGLIDE_TIME_AUTO;
  }

  strcpy(profileKey + prefixLen, "SkysightOverlay");
  const char *skysight_overlay_value = map.Get(profileKey);
  strcpy(profileKey + prefixLen, "SkysightOverlay");
  if (const char *value = map.Get(profileKey); value != nullptr)
    skysight_overlay_value = value;
  if (skysight_overlay_value != nullptr && *skysight_overlay_value != '\0') {
    pl.skysight_overlay = skysight_overlay_value;
    if (pl.overlay == PageLayout::Overlay::NONE)
      pl.overlay = PageLayout::Overlay::SKYSIGHT;
  } else {
    pl.skysight_overlay.clear();
  }

  strcpy(profileKey + prefixLen, "SkySightTime");
  if (const char *value = map.Get(profileKey); value != nullptr) {
    if (!ParseIntegerTo(std::string_view{value}, pl.skysight_time) ||
        pl.skysight_time < PageLayout::SKYSIGHT_TIME_AUTO)
      pl.skysight_time = PageLayout::SKYSIGHT_TIME_AUTO;
  }

  if (pl.overlay == PageLayout::Overlay::NONE &&
      pl.bottom == PageLayout::Bottom::WEATHER_CONTROLS &&
      pl.skysight_overlay.empty())
    pl.overlay = PageLayout::Overlay::EDL;

  pl.Normalise();

  _pl = pl;
}

void
Profile::Load(const ProfileMap &map, PageSettings &settings)
{
  for (unsigned i = 0; i < PageSettings::MAX_PAGES; ++i)
    ::Load(map, settings.pages[i], i);

  settings.Compress();

  map.Get(ProfileKeys::PagesDistinctZoom, settings.distinct_zoom);
}

void
Profile::Save(ProfileMap &map, const PageLayout &page, const unsigned i)
{
  char profileKey[32];
  int prefixLen = StringFormat(profileKey, sizeof(profileKey), "Page%u", i);
  if (prefixLen <= 0 || (size_t)prefixLen >= sizeof(profileKey))
    return;
  strcpy(profileKey + prefixLen, "InfoBoxMode");
  map.Set(profileKey, page.infobox_config.auto_switch);
  strcpy(profileKey + prefixLen, "InfoBoxPanel");
  map.Set(profileKey, page.infobox_config.panel);

  strcpy(profileKey + prefixLen, "Layout");
  map.Set(profileKey,
          page.valid
          ? (page.infobox_config.enabled
             ? tlMapAndInfoBoxes
             : tlMap)
          : tlEmpty);

  strcpy(profileKey + prefixLen, "Bottom");
  map.Set(profileKey, (unsigned)page.bottom);

  strcpy(profileKey + prefixLen, "Main");
  map.Set(profileKey, (unsigned)page.main);

  strcpy(profileKey + prefixLen, "Overlay");
  map.Set(profileKey, (unsigned)page.overlay);

  strcpy(profileKey + prefixLen, "RaspField");
  map.Set(profileKey, page.rasp_field);

  strcpy(profileKey + prefixLen, "RaspTime");
  map.Set(profileKey, page.rasp_time);

  strcpy(profileKey + prefixLen, "EdlTime");
  map.Set(profileKey, page.edl_time);

  strcpy(profileKey + prefixLen, "EdlIsobar");
  map.Set(profileKey, page.edl_isobar);

  strcpy(profileKey + prefixLen, "XCThermLayer");
  map.Set(profileKey, page.xctherm_layer);

  strcpy(profileKey + prefixLen, "XCThermTime");
  map.Set(profileKey, page.xctherm_time);

  strcpy(profileKey + prefixLen, "EumetLayer");
  map.Set(profileKey, page.eumet_layer);

  /* Remove the split provider keys after migrating an old profile. */
  strcpy(profileKey + prefixLen, "RadarProduct");
  map.Remove(profileKey);
  strcpy(profileKey + prefixLen, "SatelliteLayer");
  map.Remove(profileKey);

  strcpy(profileKey + prefixLen, "WeGlideLayer");
  map.Set(profileKey, page.weglide_layer.c_str());

  strcpy(profileKey + prefixLen, "WeGlideTime");
  StaticString<32> weglide_time;
  weglide_time.Format("%lld", (long long)page.weglide_time);
  map.Set(profileKey, weglide_time.c_str());

  strcpy(profileKey + prefixLen, "SkysightOverlay");
  map.Set(profileKey, page.skysight_overlay.c_str());

  strcpy(profileKey + prefixLen, "SkySightTime");
  StaticString<32> skysight_time;
  skysight_time.Format("%lld", (long long)page.skysight_time);
  map.Set(profileKey, skysight_time.c_str());
}


void
Profile::Save(ProfileMap &map, const PageSettings &settings)
{
  for (unsigned i = 0; i < PageSettings::MAX_PAGES; ++i)
    Save(map, settings.pages[i], i);
}
