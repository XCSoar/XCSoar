// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "OverlayLook.hpp"
#include "FontDescription.hpp"
#include "Screen/Layout.hpp"
#include "Resources.hpp"

void
OverlayLook::Initialise([[maybe_unused]] const Font &font,
                        const Font &bold_font, bool _dark_mode)
{
  dark_mode = _dark_mode;
  map_scale_left_icon.LoadResource(IDB_MAPSCALE_LEFT_ALL, false);
  map_scale_right_icon.LoadResource(IDB_MAPSCALE_RIGHT_ALL, false);
  contour_spacing_icon.LoadResource(IDB_CONTOUR_SPACING_ALL, false);
  auto_zoom_icon.LoadResource(IDB_AUTO_ZOOM_ALL, false);
  pan_icon.LoadResource(IDB_PAN_ALL, false);
  overlay_font = &bold_font;
  value_font.Load(FontDescription(Layout::FontScale(20), true));
  crosshair_pen.Create(Pen::SOLID, Layout::ScalePenWidth(2), COLOR_DARK_GRAY);
  crosshair_pen_alias.Create(Pen::SOLID, Layout::ScalePenWidth(2), COLOR_WHITE);
}
