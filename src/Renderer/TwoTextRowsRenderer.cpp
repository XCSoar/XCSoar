// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TwoTextRowsRenderer.hpp"
#include "BadgeRenderer.hpp"
#include "ui/canvas/Canvas.hpp"
#include "Screen/Layout.hpp"
#include "ui/dim/Rect.hpp"

#include <algorithm>

unsigned
TwoTextRowsRenderer::CalculateLayout(const Font &_first_font,
                                     const Font &_second_font) noexcept
{
  const unsigned first_font_height = _first_font.GetHeight();
  const unsigned second_font_height = _second_font.GetHeight();
  const unsigned text_padding = Layout::GetTextPadding();
  const unsigned max_height = Layout::GetMaximumControlHeight();
  const unsigned padded_height =
    first_font_height + second_font_height + 3 * text_padding;
  const unsigned row_height = std::max(padded_height, max_height);

  unsigned vertical_padding =
    (row_height - first_font_height - second_font_height) / 3;

  first_font = &_first_font;
  second_font = &_second_font;
  x = text_padding;
  first_y = vertical_padding;
  second_y = first_y + first_font_height + vertical_padding;

  return row_height;
}

void
TwoTextRowsRenderer::PrepareRow(const PixelRect &rc) const noexcept
{
  if (rc.top == edge_row_top)
    return;

  edge_row_top = rc.top;
  first_row_right_edge = second_row_right_edge = 0;
}

void
TwoTextRowsRenderer::DrawFirstRow(Canvas &canvas, const PixelRect &rc,
                                  const char *text) const noexcept
{
  PrepareRow(rc);

  canvas.Select(*first_font);
  first_row_right_edge = rc.left + x + (int)canvas.CalcTextWidth(text);
  canvas.DrawClippedText({rc.left + x, rc.top + first_y}, rc, text);
}

void
TwoTextRowsRenderer::DrawSecondRow(Canvas &canvas, const PixelRect &rc,
                                   const char *text) const noexcept
{
  PrepareRow(rc);

  canvas.Select(*second_font);
  second_row_right_edge = rc.left + x + (int)canvas.CalcTextWidth(text);
  canvas.DrawClippedText({rc.left + x, rc.top + second_y}, rc, text);
}

int
TwoTextRowsRenderer::DrawRightFirstRow(Canvas &canvas, const PixelRect &rc,
                                       const char *text) const noexcept
{
  PrepareRow(rc);

  canvas.Select(*second_font);
  int text_width = canvas.CalcTextWidth(text);
  int text_x = rc.right - x - text_width;
  if (text_x < rc.left)
    /* text is too large: skip it completely (is there something
       better we can do?) */
    return rc.right;

  /* skip if it would overlap the left text from DrawFirstRow() */
  if (first_row_right_edge > 0 && text_x < first_row_right_edge + x)
    return rc.right;

  canvas.DrawText({text_x, rc.top + first_y}, text);
  return text_x - x;
}

int
TwoTextRowsRenderer::DrawRightSecondRow(Canvas &canvas, const PixelRect &rc,
                                        const char *text) const noexcept
{
  PrepareRow(rc);

  canvas.Select(*second_font);
  int text_width = canvas.CalcTextWidth(text);
  int text_x = rc.right - x - text_width;
  if (text_x < rc.left)
    /* text is too large: skip it completely (is there something
       better we can do?) */
    return rc.right;

  /* skip if it would overlap the left text from DrawSecondRow() */
  if (second_row_right_edge > 0 && text_x < second_row_right_edge + x)
    return rc.right;

  canvas.DrawText({text_x, rc.top + second_y}, text);
  return text_x - x;
}

int
TwoTextRowsRenderer::DrawRightBadge(Canvas &canvas, const DialogLook &look,
                                    const PixelRect &rc,
                                    int y, const Font &row_font,
                                    const char *text, BadgeStyle style,
                                    unsigned progress_percent) const noexcept
{
  const PixelSize size = GetBadgeSize(*second_font, text);

  PixelRect badge_rc;
  badge_rc.right = rc.right - x;
  badge_rc.left = std::max(rc.left + x, badge_rc.right - (int)size.width);
  badge_rc.top = rc.top + y +
    ((int)row_font.GetHeight() - (int)size.height) / 2;
  badge_rc.bottom = badge_rc.top + (int)size.height;

  DrawBadge(canvas, look, *second_font, badge_rc, text, style,
            progress_percent);
  return badge_rc.left - x;
}

int
TwoTextRowsRenderer::DrawRightBadge(Canvas &canvas, const DialogLook &look,
                                    const PixelRect &rc,
                                    const char *text, BadgeStyle style,
                                    unsigned progress_percent) const noexcept
{
  return DrawRightBadge(canvas, look, rc, first_y, *first_font, text, style,
                        progress_percent);
}

int
TwoTextRowsRenderer::DrawRightSecondRowBadge(Canvas &canvas,
                                             const DialogLook &look,
                                             const PixelRect &rc,
                                             const char *text,
                                             BadgeStyle style) const noexcept
{
  return DrawRightBadge(canvas, look, rc, second_y, *second_font, text, style,
                        0);
}
