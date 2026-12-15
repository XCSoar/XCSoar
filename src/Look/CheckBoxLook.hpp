// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/canvas/Color.hpp"
#include "ui/canvas/Brush.hpp"

class Font;

struct CheckBoxLook {
  const Font *font;

  Brush focus_background_brush;

  struct StateLook {
    Brush box_brush;
    Brush border_brush;

    Brush check_brush;

    Color text_color;
  } standard, focused, pressed, disabled;

  void Initialise(const Font &_font, bool dark_mode = false);
};
