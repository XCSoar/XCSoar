// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>

struct PixelRect;
class Font;
class Canvas;
struct DialogLook;
enum class BadgeStyle : uint8_t;

/**
 * A helper for drawing two text rows into a rectangular area.
 */
class TwoTextRowsRenderer {
  const Font *first_font, *second_font;

  int x, first_y, second_y;

  /** Right edge of the last DrawFirstRow() text, or 0 if not yet drawn. */
  mutable int first_row_right_edge = 0;

  /** Right edge of the last DrawSecondRow() text, or 0 if not yet drawn. */
  mutable int second_row_right_edge = 0;

  /**
   * Top of the row the edges above were measured in.  Cleared when a
   * draw method is called for a different row so right-before-left
   * callers are not affected by the previous item.
   */
  mutable int edge_row_top = 0x7fffffff;

  void PrepareRow(const PixelRect &rc) const noexcept;

  int DrawRightBadge(Canvas &canvas, const DialogLook &look,
                     const PixelRect &rc, int y, const Font &row_font,
                     const char *text, BadgeStyle style,
                     unsigned progress_percent) const noexcept;

public:
  /**
   * @return the row height (including top and bottom padding)
   */
  unsigned CalculateLayout(const Font &_first_font,
                           const Font &_second_font) noexcept;

  const Font &GetFirstFont() const noexcept {
    return *first_font;
  }

  const Font &GetSecondFont() const noexcept {
    return *second_font;
  }

  int GetX() const noexcept {
    return x;
  }

  int GetFirstY() const noexcept {
    return first_y;
  }

  int GetSecondY() const noexcept {
    return second_y;
  }

  void DrawFirstRow(Canvas &canvas, const PixelRect &rc,
                    const char *text) const noexcept;

  void DrawSecondRow(Canvas &canvas, const PixelRect &rc,
                     const char *text) const noexcept;

  /**
   * Draws a right-aligned column in the first row (but with the
   * second font which is usually smaller) and returns the new "right"
   * coordinate.  Skips drawing if it would overlap text previously
   * drawn by DrawFirstRow() in the same row.
   */
  int DrawRightFirstRow(Canvas &canvas, const PixelRect &rc,
                        const char *text) const noexcept;

  /**
   * Draws a right-aligned column in the second row and returns the
   * new "right" coordinate.  Skips drawing if it would overlap text
   * previously drawn by DrawSecondRow() in the same row.
   */
  int DrawRightSecondRow(Canvas &canvas, const PixelRect &rc,
                         const char *text) const noexcept;

  /**
   * Draws a right-aligned badge in the first row with the second font
   * and returns the new "right" coordinate.  Call this before
   * DrawFirstRow() and pass the reduced rectangle there, so that a
   * long text is clipped instead of the badge.
   */
  int DrawRightBadge(Canvas &canvas, const DialogLook &look,
                     const PixelRect &rc,
                     const char *text, BadgeStyle style,
                     unsigned progress_percent=0) const noexcept;

  /**
   * Like DrawRightBadge(), but in the second row.  Call this before
   * DrawSecondRow().
   */
  int DrawRightSecondRowBadge(Canvas &canvas, const DialogLook &look,
                              const PixelRect &rc,
                              const char *text,
                              BadgeStyle style) const noexcept;
};
