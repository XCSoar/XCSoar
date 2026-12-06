// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/canvas/Icon.hpp"
#include "ui/canvas/Font.hpp"
#include "ui/canvas/Pen.hpp"

struct OverlayLook {

  MaskedIcon map_scale_left_icon;
  MaskedIcon map_scale_right_icon;
  MaskedIcon contour_spacing_icon;
  MaskedIcon auto_zoom_icon;
  MaskedIcon pan_icon;

  const Font *overlay_font;
  Font value_font;

  bool dark_mode = false;

  Pen crosshair_pen;
  Pen crosshair_pen_alias;

  void Initialise(const Font &font, const Font &bold_font,
                  bool dark_mode);
};
