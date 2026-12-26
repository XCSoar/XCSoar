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
 * All styles except #OUTLINE are filled boxes, which differ only by
 * colour.  Therefore the text must always name the state.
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
  OUTLINE,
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
 * A filled badge has the colour of its style on a plain row.  That
 * colour could disappear on a selected, focused or pressed row, so
 * there the badge swaps the text and background colours of the row.
 * An outline always has the text colour.  Displays without colours
 * get pure black and white.
 *
 * The current text and background colours of the #Canvas must be those
 * of the row; #ListControl sets them for each item.
 *
 * @param rc the box, usually as large as GetBadgeSize(); the text is
 * clipped if the box is narrower
 */
void
DrawBadge(Canvas &canvas, const DialogLook &look, const Font &font,
          const PixelRect &rc, const char *text, BadgeStyle style) noexcept;
