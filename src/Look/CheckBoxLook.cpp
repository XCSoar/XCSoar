// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "CheckBoxLook.hpp"
#include "Colors.hpp"
#include "Asset.hpp"

void
CheckBoxLook::Initialise(const Font &_font, bool dark_mode)
{
  font = &_font;

  if (dark_mode) {
    focus_background_brush.Create(COLOR_XCSOAR);

    standard.box_brush.Create(COLOR_DARK_THEME_LIST);
    standard.border_brush.Create(COLOR_LIGHT_GRAY);
    standard.check_brush.Create(COLOR_WHITE);
    standard.text_color = COLOR_WHITE;

    focused.box_brush.Create(COLOR_DARK_THEME_LIST);
    focused.border_brush.Create(COLOR_WHITE);
    focused.check_brush.Create(COLOR_WHITE);
    focused.text_color = COLOR_WHITE;

    pressed.box_brush.Create(DarkColor(COLOR_XCSOAR_LIGHT));
    pressed.border_brush.Create(COLOR_WHITE);
    pressed.check_brush.Create(COLOR_WHITE);
    pressed.text_color = COLOR_WHITE;

    disabled.box_brush.Create(COLOR_DARK_THEME_LIST);
    disabled.border_brush.Create(COLOR_GRAY);
    disabled.check_brush.Create(COLOR_GRAY);
    disabled.text_color = COLOR_GRAY;
  } else {
    focus_background_brush.Create(COLOR_XCSOAR_DARK);

    standard.box_brush.Create(COLOR_WHITE);
    standard.border_brush.Create(IsDithered()
                                 ? COLOR_BLACK
                                 : COLOR_BUTTON_RING);
    standard.check_brush.Create(COLOR_BLACK);
    standard.text_color = COLOR_BLACK;

    focused.box_brush.Create(COLOR_WHITE);
    focused.border_brush.Create(COLOR_BLACK);
    focused.check_brush.Create(COLOR_BLACK);
    focused.text_color = COLOR_WHITE;

    pressed.box_brush.Create(COLOR_XCSOAR_LIGHT);
    pressed.border_brush.Create(COLOR_BLACK);
    pressed.check_brush.Create(COLOR_BLACK);
    pressed.text_color = COLOR_WHITE;

    disabled.box_brush.Create(COLOR_WHITE);
    disabled.border_brush.Create(COLOR_GRAY);
    disabled.check_brush.Create(COLOR_GRAY);
    disabled.text_color = COLOR_GRAY;
  }
}
