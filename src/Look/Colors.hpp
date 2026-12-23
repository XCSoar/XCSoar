// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/canvas/Color.hpp"

#ifdef XCSOAR_TESTING
static constexpr Color COLOR_XCSOAR_LIGHT = Color(0xed, 0x90, 0x90);
static constexpr Color COLOR_XCSOAR = Color(0xd0, 0x17, 0x17);
static constexpr Color COLOR_XCSOAR_DARK = Color(0x5d, 0x0a, 0x0a);
#else
static constexpr Color COLOR_XCSOAR_LIGHT = Color(0xaa, 0xc9, 0xe4);
static constexpr Color COLOR_XCSOAR = Color(0x3f, 0x76, 0xa8);
static constexpr Color COLOR_XCSOAR_DARK = Color(0x00, 0x31, 0x5e);
#endif

/**
 * Dark mode color palette derived from the XCSoar brand color.
 */
static constexpr Color COLOR_DARK_THEME_BACKGROUND =
  Color(0x0a, 0x15, 0x1f);
static constexpr Color COLOR_DARK_THEME_CAPTION =
  Color(0x10, 0x10, 0x10);
static constexpr Color COLOR_DARK_THEME_CAPTION_INACTIVE =
  Color(0x30, 0x30, 0x30);
static constexpr Color COLOR_DARK_THEME_LIST =
  Color(0x2a, 0x2a, 0x2a);
static constexpr Color COLOR_DARK_THEME_LIST_SELECTED =
  Color(0x3a, 0x3a, 0x3a);
static constexpr Color COLOR_DARK_THEME_BUTTON =
  Color(0x1e, 0x33, 0x48);
static constexpr Color COLOR_DARK_THEME_GRADIENT_TOP =
  Color(0x14, 0x22, 0x32);

/**
 * Light mode dialog background colors (warm parchment tint).
 */
static constexpr Color COLOR_DIALOG_BACKGROUND =
  Color(0xe2, 0xdc, 0xbe);
static constexpr Color COLOR_DIALOG_GRADIENT_TOP =
  Color(0xf0, 0xeb, 0xd4);

/**
 * Admonition colors for Markdown rendering.
 */
static constexpr Color COLOR_ADMONITION_IMPORTANT =
  Color(0xd0, 0x6b, 0x00);
static constexpr Color COLOR_ADMONITION_IMPORTANT_DARK =
  Color(0xff, 0xa0, 0x30);
static constexpr Color COLOR_ADMONITION_TIP =
  Color(0x00, 0x80, 0x00);

/**
 * A muted green readable on light backgrounds.
 * Standard COLOR_GREEN (0,255,0) is too bright on white.
 */
static constexpr Color COLOR_LIGHT_GREEN = Color(0x00, 0xc0, 0x00);

/**
 * A dark amber readable on light backgrounds.
 * Standard COLOR_YELLOW (255,255,0) is invisible on white.
 */
static constexpr Color COLOR_AMBER = Color(0xb3, 0x5a, 0x00);

/**
 * Fill colours of the badges in dialog lists.
 */
static constexpr Color COLOR_BADGE_SUCCESS = Color(0x15, 0x80, 0x3d);
static constexpr Color COLOR_BADGE_SUCCESS_DARK = Color(0x4a, 0xde, 0x80);
static constexpr Color COLOR_BADGE_WARNING = COLOR_AMBER;
static constexpr Color COLOR_BADGE_WARNING_DARK = Color(0xea, 0xb3, 0x08);
static constexpr Color COLOR_BADGE_DANGER = Color(0xdc, 0x26, 0x26);
static constexpr Color COLOR_BADGE_DANGER_DARK = Color(0xf8, 0x71, 0x71);
static constexpr Color COLOR_BADGE_NEUTRAL = Color(0xe2, 0xe5, 0xe9);
static constexpr Color COLOR_BADGE_NEUTRAL_DARK = Color(0x4b, 0x4f, 0x56);

/**
 * Airspace warning list / map-item status badge colours.
 */
static constexpr Color COLOR_AIRSPACE_WARNING_INSIDE =
  Color(254, 50, 50);
static constexpr Color COLOR_AIRSPACE_WARNING_NEAR =
  Color(254, 254, 50);
static constexpr Color COLOR_AIRSPACE_WARNING_INSIDE_ACK =
  Color(254, 100, 100);
static constexpr Color COLOR_AIRSPACE_WARNING_NEAR_ACK =
  Color(254, 254, 100);

/**
 * Badge fill for a clearance status.  Saturated so it sits with the
 * red Inside and yellow Near badges.  The caption is black.  The
 * row name stays dim; see COLOR_CLEARANCE.
 */
static constexpr Color COLOR_AIRSPACE_CLEARED = Color(0x00, 0xc8, 0x00);

/**
 * Dim green for a cleared airspace name, analogous to COLOR_GRAY
 * for a day-acknowledged row.
 */
static constexpr Color COLOR_CLEARANCE = Color(0x00, 0x80, 0x00);

/**
 * Text colour for an airspace that has clearance.
 *
 * The name is dimmed so a cleared row reads as quieter than an
 * active warning.  On a light list, keep white when the list has
 * already chosen it for the cursor: this green disappears on that
 * blue bar.
 */
[[nodiscard]]
constexpr Color
AirspaceClearanceTextColor(bool dark_mode, Color row_text) noexcept
{
  if (!dark_mode && row_text == COLOR_WHITE)
    return row_text;
  return COLOR_CLEARANCE;
}

/**
 * XCTherm overlay palette.
 */
static constexpr Color COLOR_XCTHERM_BLUE = Color(0x00, 0x00, 0xc8);
static constexpr Color COLOR_XCTHERM_BRIGHT_CYAN = Color(0x00, 0xd0, 0xff);
static constexpr Color COLOR_XCTHERM_SKY_BLUE = Color(0x60, 0xe0, 0xff);
static constexpr Color COLOR_XCTHERM_LIGHT_BLUE = Color(0xa0, 0xe8, 0xff);
static constexpr Color COLOR_XCTHERM_PALE_BLUE = Color(0xc8, 0xf0, 0xff);
static constexpr Color COLOR_XCTHERM_CREAM = Color(0xf0, 0xf0, 0xc0);
static constexpr Color COLOR_XCTHERM_YELLOW = Color(0xff, 0xff, 0x00);
static constexpr Color COLOR_XCTHERM_GOLD = Color(0xff, 0xd0, 0x00);
static constexpr Color COLOR_XCTHERM_ORANGE = Color(0xff, 0xa0, 0x00);
static constexpr Color COLOR_XCTHERM_RED_ORANGE = Color(0xff, 0x40, 0x00);
static constexpr Color COLOR_XCTHERM_RED = Color(0xff, 0x00, 0x00);
static constexpr Color COLOR_XCTHERM_PURPLE = Color(0xa0, 0x20, 0xf0);

/** Wind arrow: the average wind of an external sensor (map overlay). */
static constexpr Color COLOR_WIND_ARROW_EXTERNAL = Color(0x80, 0x80, 0xff);

/** Wind arrow: the instantaneous wind of an external sensor. */
static constexpr Color COLOR_WIND_ARROW_INSTANTANEOUS =
  Color(0x80, 0xff, 0x80);

static constexpr uint8_t ALPHA_OVERLAY = 0xA0;
