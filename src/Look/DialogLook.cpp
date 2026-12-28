// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DialogLook.hpp"
#include "FontDescription.hpp"
#include "Colors.hpp"
#include "Screen/Layout.hpp"
#include "Asset.hpp"

#include <algorithm>

#ifdef EYE_CANDY
#include "Resources.hpp"
#endif

void
DialogLook::LoadFonts()
{
  /* FontScale applies DPI, Text size, and the close-view shrink.
     Cap at the short edge / 20 so menus, forms, headings and status
     text stay on the screen.  Map labels are not capped. */
  const unsigned cap    = Layout::min_screen_pixels / 20;
  const unsigned height = std::min(Layout::FontScale(12), cap);
  const FontDescription text_font_d(height);

  const FontDescription small_font_d =
    text_font_d.WithHeight(text_font_d.GetHeight() * 3u / 4u);

  text_font.Load(text_font_d);
  small_font.Load(small_font_d);
  small_font_bold.Load(small_font_d.WithBold());

  /* QuickGuide **bold** and list emphasis use bold_font; buttons use
     text_font on e-paper (see Initialise). */
  bold_font.Load(text_font_d.WithBold());

  /* H1 = 150% of text size, H2 = 125%, both inside the same cap. */
  const FontDescription heading1_d =
    text_font_d.WithHeight(std::min(height * 3u / 2u, cap));
  const FontDescription heading2_d =
    text_font_d.WithHeight(std::min(height * 5u / 4u, cap));
  heading1_font.Load(heading1_d.WithBold());
  heading2_font.Load(heading2_d.WithBold());
}

void
DialogLook::Initialise(bool _dark_mode)
{
  dark_mode = _dark_mode;

  LoadFonts();

  caption.font = &text_font;

#ifdef EYE_CANDY
  caption.background_bitmap.Load(IDB_DIALOGTITLE);
#endif

  if (dark_mode) {
    caption.text_color = COLOR_WHITE;
    caption.background_color = COLOR_DARK_THEME_CAPTION;
    caption.inactive_background_color = COLOR_DARK_THEME_CAPTION_INACTIVE;

    SetBackgroundColor(COLOR_DARK_THEME_BACKGROUND);
    /* subtle gradient: lighter at top, base color at bottom */
    background_gradient_top_color = COLOR_DARK_THEME_GRADIENT_TOP;
    text_color = COLOR_WHITE;

    focused.background_color = COLOR_XCSOAR;
    focused.text_color = COLOR_WHITE;
    focused.border_pen.Create(Layout::FastScale(1) + 2, COLOR_WHITE);

    list.background_color = COLOR_DARK_THEME_LIST;
    list.text_color = COLOR_WHITE;
    list.selected.background_color = COLOR_DARK_THEME_LIST_SELECTED;
    list.selected.text_color = COLOR_WHITE;
    list.focused.background_color = COLOR_XCSOAR_DARK;
    list.focused.text_color = COLOR_WHITE;
    list.pressed.background_color = DarkColor(COLOR_YELLOW);
    list.pressed.text_color = COLOR_WHITE;
    list.badge.accent = COLOR_XCSOAR_LIGHT;
    list.badge.success = COLOR_BADGE_SUCCESS_DARK;
    list.badge.warning = COLOR_BADGE_WARNING_DARK;
    list.badge.danger = COLOR_BADGE_DANGER_DARK;
    list.badge.text_color = COLOR_BLACK;
    list.badge.neutral = COLOR_BADGE_NEUTRAL_DARK;
    list.badge.neutral_text_color = COLOR_WHITE;
    list.badge.progress = COLOR_XCSOAR;
  } else {
    caption.text_color = COLOR_BLACK;
    caption.background_color = IsDithered() ? COLOR_BLACK : COLOR_XCSOAR_DARK;
    caption.inactive_background_color = COLOR_GRAY;

    if (IsDithered())
      SetBackgroundColor(COLOR_WHITE);
    else {
      SetBackgroundColor(COLOR_DIALOG_BACKGROUND);
      /* subtle gradient: lighter at top, base color at bottom */
      background_gradient_top_color = COLOR_DIALOG_GRADIENT_TOP;
    }
    text_color = COLOR_BLACK;

    focused.background_color = COLOR_XCSOAR_DARK;
    focused.text_color = COLOR_WHITE;
    focused.border_pen.Create(Layout::FastScale(1) + 2, COLOR_BLACK);

    list.background_color = COLOR_WHITE;
    list.text_color = COLOR_BLACK;
    list.selected.background_color = IsDithered()
      ? COLOR_VERY_LIGHT_GRAY : COLOR_XCSOAR_LIGHT;
    list.selected.text_color = COLOR_BLACK;
    list.focused.background_color = IsDithered() ? COLOR_BLACK : COLOR_XCSOAR;
    list.focused.text_color = COLOR_WHITE;
    list.pressed.background_color = COLOR_YELLOW;
    list.pressed.text_color = COLOR_BLACK;
    list.badge.accent = COLOR_XCSOAR;
    list.badge.success = COLOR_BADGE_SUCCESS;
    list.badge.warning = COLOR_BADGE_WARNING;
    list.badge.danger = COLOR_BADGE_DANGER;
    list.badge.text_color = COLOR_WHITE;
    list.badge.neutral = COLOR_BADGE_NEUTRAL;
    list.badge.neutral_text_color = COLOR_BLACK;
    list.badge.progress = COLOR_XCSOAR_LIGHT;
  }

  button.Initialise(bold_font, dark_mode);

  /* #ButtonState::SELECTED (action bar) matches a focused list row; in dark
     mode use the same bright `focused` (COLOR_XCSOAR) as dialog/tab focus
     list.focused in dark is darker (XCSOAR_DARK) */
  {
    if (dark_mode) {
      button.selected.background_color = focused.background_color;
      button.selected.foreground_color = focused.text_color;
    } else {
      const auto &h = list.focused;
      button.selected.background_color = h.background_color;
      button.selected.foreground_color = h.text_color;
    }
    button.selected.foreground_brush.Create(button.selected.foreground_color);
    if (dark_mode) {
      button.selected.CreateBorder(
        LightColor(button.selected.background_color),
        DarkColor(button.selected.background_color));
    } else if (IsDithered()) {
      button.selected.CreateBorder(COLOR_WHITE, COLOR_WHITE);
    } else if (!HasColors()) {
      button.selected.CreateBorder(LightColor(COLOR_DARK_GRAY), COLOR_BLACK);
    } else {
      button.selected.CreateBorder(
        LightColor(button.selected.background_color),
        DarkColor(button.selected.background_color));
    }
  }

  check_box.Initialise(text_font, dark_mode);

  list.font = &text_font;
  list.font_bold = &bold_font;
}

void
DialogLook::SetBackgroundColor(Color color)
{
  background_color = color;
  background_gradient_top_color = color;
  background_brush.Create(color);
}

Color
DialogLook::ReadOnlyValueBackground() const noexcept
{
  return dark_mode ? DarkColor(list.background_color) : Color(0xf0, 0xf0, 0xf0);
}

Color
DialogLook::ReadOnlyValueBorderColor() const noexcept
{
  return dark_mode ? COLOR_GRAY : COLOR_BLACK;
}
