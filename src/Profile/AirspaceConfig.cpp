// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "AirspaceConfig.hpp"
#include "Map.hpp"
#include "Keys.hpp"
#include "Renderer/AirspaceRendererSettings.hpp"
#include "Airspace/AirspaceComputerSettings.hpp"
#include "util/StringFormat.hpp"

#include <cassert>

#ifdef HAVE_HTTP
#include "NotamConfig.hpp"
#endif

template <size_t N>
static const char *
MakeAirspaceSettingName(char (&buffer)[N], const char *prefix, unsigned n)
{
  if (prefix == nullptr || prefix[0] == '\0')
    prefix = "";

  const int written = StringFormat(buffer, N, "%s%u", prefix, n);
  assert(written > 0 && written < (int)N);
  if (written <= 0 || static_cast<size_t>(written) >= N)
    buffer[0] = '\0';

  return buffer;
}

void
Profile::Load(const ProfileMap &map, AirspaceRendererSettings &settings)
{
  map.GetEnum(ProfileKeys::AirspaceLabelSelection, settings.label_selection);
  map.Get(ProfileKeys::AirspaceShowNOTAMLabels, settings.show_notam_labels);
  map.Get(ProfileKeys::AirspaceBlackOutline, settings.black_outline);
  map.GetEnum(ProfileKeys::AltMode, settings.altitude_mode);
  map.Get(ProfileKeys::ClipAlt, settings.clip_altitude);

  map.GetEnum(ProfileKeys::AirspaceFillMode, settings.fill_mode);

  for (unsigned i = 0; i < AIRSPACECLASSCOUNT; i++)
    Load(map, i, settings.classes[i]);
}

void
Profile::Load(const ProfileMap &map,
              unsigned i, AirspaceClassRendererSettings &settings)
{
  char name[64];

  MakeAirspaceSettingName(name, "AirspaceDisplay", i);
  map.Get(name, settings.display);

  MakeAirspaceSettingName(name, "AirspaceBorderColor", i);
  map.GetColor(name, settings.border_color);

  MakeAirspaceSettingName(name, "AirspaceFillColor", i);
  map.GetColor(name, settings.fill_color);

  MakeAirspaceSettingName(name, "AirspaceBorderWidth", i);
  map.Get(name, settings.border_width);

  MakeAirspaceSettingName(name, "AirspaceFillMode", i);
  map.GetEnum(name, settings.fill_mode);
}

void
Profile::Load(const ProfileMap &map, AirspaceComputerSettings &settings)
{
  map.Get(ProfileKeys::AirspaceWarning, settings.enable_warnings);
  map.Get(ProfileKeys::AltMargin, settings.warnings.altitude_warning_margin);
  map.Get(ProfileKeys::WarningTime, settings.warnings.warning_time);
  map.Get(ProfileKeys::AcknowledgementTime,
          settings.warnings.acknowledgement_time);
  map.Get(ProfileKeys::RepetitiveSound, settings.warnings.repetitive_sound);

  char name[64];
  for (unsigned i = 0; i < AIRSPACECLASSCOUNT; i++) {
    MakeAirspaceSettingName(name, "AirspaceWarning", i);
    map.Get(name, settings.warnings.class_warnings[i]);

    MakeAirspaceSettingName(name, "AirspaceClearance", i);
    map.Get(name, settings.warnings.class_clearance_allowed[i]);
  }

#ifdef HAVE_HTTP
  // Load NOTAM settings via NotamConfig
  Profile::LoadNOTAMSettings(map, settings.notam);
#endif
}

void
Profile::SetAirspaceMode(ProfileMap &map,
                         unsigned i, bool display, bool warning)
{
  char name[64];

  MakeAirspaceSettingName(name, "AirspaceDisplay", i);
  map.Set(name, display);

  MakeAirspaceSettingName(name, "AirspaceWarning", i);
  map.Set(name, warning);
}

void
Profile::SetAirspaceClearance(ProfileMap &map,
                              unsigned i, bool clearance_allowed)
{
  char name[64];
  MakeAirspaceSettingName(name, "AirspaceClearance", i);
  map.Set(name, clearance_allowed);
}

void
Profile::SetAirspaceBorderWidth(ProfileMap &map,
                                unsigned i, unsigned border_width)
{
  char name[64];
  MakeAirspaceSettingName(name, "AirspaceBorderWidth", i);
  map.Set(name, border_width);
}

void
Profile::SetAirspaceBorderColor(ProfileMap &map,
                                unsigned i, const RGB8Color &color)
{
  char name[64];
  MakeAirspaceSettingName(name, "AirspaceBorderColor", i);
  map.SetColor(name, color);
}

void
Profile::SetAirspaceFillColor(ProfileMap &map,
                              unsigned i, const RGB8Color &color)
{
  char name[64];
  MakeAirspaceSettingName(name, "AirspaceFillColor", i);
  map.SetColor(name, color);
}

void
Profile::SetAirspaceFillMode(ProfileMap &map, unsigned i, uint8_t mode)
{
  char name[64];
  MakeAirspaceSettingName(name, "AirspaceFillMode", i);
  map.SetEnum(name, (AirspaceClassRendererSettings::FillMode)mode);
}
