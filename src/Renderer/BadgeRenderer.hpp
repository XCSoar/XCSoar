// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>

struct PixelRect;
struct PixelSize;
class Color;
class Canvas;
class Font;
struct DialogLook;

/**
 * The styles differ only by colour, therefore the text must always name
 * the state.
 */
enum class BadgeStyle : uint8_t {
  /** in use or worth acting on, e.g. "Active"; not a safety colour */
  ACCENT,

  /** something is OK, e.g. "Connected" */
  SUCCESS,

  /** something needs attention or is changing, e.g. "Starting..." */
  WARNING,

  /** something is broken */
  DANGER,

  /** a neutral state, e.g. "Off" or "Expired" */
  NEUTRAL,

  COUNT
};

/**
 * Determine the size of a badge, including its padding.
 */
[[gnu::pure]]
PixelSize
GetBadgeSize(const Font &font, const char *text) noexcept;

/**
 * Draw only the rounded box of a badge, for a caller which has its own
 * colours and layout.
 */
void
DrawBadgeBox(Canvas &canvas, const PixelRect &rc, Color color) noexcept;

/**
 * Draw a short status text on a rounded box.
 *
 * The colour of a style could disappear on a selected, focused or
 * pressed row, so there the badge normally swaps the text and background
 * colours of the row.  By default, only #NEUTRAL looks the same on all
 * rows.  Displays without colours get pure black and white, with an
 * outline for #NEUTRAL.
 *
 * The current text and background colours of the #Canvas must be those
 * of the row; #ListControl sets them for each item.
 *
 * @param rc the box, usually as large as GetBadgeSize(); the text is
 * clipped if the box is narrower
 * @param progress_percent how much of a #NEUTRAL box is filled; ignored
 * for other styles and on displays without colours
 * @param keep_style on colour displays, keep a non-neutral style fill on
 * a selected row and frame it with the row text colour instead of
 * swapping to the row colours
 */
void
DrawBadge(Canvas &canvas, const DialogLook &look, const Font &font,
          const PixelRect &rc, const char *text, BadgeStyle style,
          unsigned progress_percent=0, bool keep_style=false) noexcept;
