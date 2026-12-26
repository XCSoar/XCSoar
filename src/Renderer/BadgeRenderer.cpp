// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "BadgeRenderer.hpp"
#include "Asset.hpp"
#include "Look/DialogLook.hpp"
#include "Screen/Layout.hpp"
#include "ui/canvas/Brush.hpp"
#include "ui/canvas/Canvas.hpp"
#include "ui/canvas/Font.hpp"

#include <algorithm>

static constexpr unsigned HORIZONTAL_PADDING_PT = 4;
static constexpr unsigned VERTICAL_PADDING_PT = 1;
static constexpr unsigned CORNER_DIAMETER_PT = 6;

PixelSize
GetBadgeSize(const Font &font, const char *text) noexcept
{
  return {
    font.TextSize(text).width + 2 * Layout::VptScale(HORIZONTAL_PADDING_PT),
    font.GetHeight() + 2 * Layout::VptScale(VERTICAL_PADDING_PT),
  };
}

[[gnu::pure]]
static Color
GetFillColor(const DialogLook &look, BadgeStyle style) noexcept
{
  switch (style) {
  case BadgeStyle::ACCENT:
  case BadgeStyle::OUTLINE:
    break;

  case BadgeStyle::SUCCESS:
    return look.list.badge.success;

  case BadgeStyle::WARNING:
    return look.list.badge.warning;

  case BadgeStyle::DANGER:
    return look.list.badge.danger;
  }

  return look.list.badge.accent;
}

static void
DrawBox(Canvas &canvas, const PixelRect &rc, Color color,
        unsigned corner) noexcept
{
  canvas.SelectNullPen();
  canvas.Select(Brush(color));
  canvas.DrawRoundRectangle(rc, PixelSize{corner});
}

[[gnu::pure]]
static unsigned
GetCorner(const PixelRect &rc) noexcept
{
  return std::min(Layout::VptScale(CORNER_DIAMETER_PT), rc.GetHeight());
}

void
DrawBadgeBox(Canvas &canvas, const PixelRect &rc, Color color) noexcept
{
  DrawBox(canvas, rc, color, GetCorner(rc));
}

void
DrawBadge(Canvas &canvas, const DialogLook &look, const Font &font,
          const PixelRect &rc, const char *text, BadgeStyle style) noexcept
{
  const Color text_color = canvas.GetTextColor();

  /* dithering the shade of a pressed row would blur the small text */
  const Color row_color = HasColors()
    ? canvas.GetBackgroundColor()
    : (text_color == COLOR_WHITE ? COLOR_BLACK : COLOR_WHITE);

  const bool colored = HasColors() && style != BadgeStyle::OUTLINE &&
    row_color == look.list.background_color;

  DrawBadgeBox(canvas, rc, colored ? GetFillColor(look, style) : text_color);

  if (style == BadgeStyle::OUTLINE) {
    /* two filled boxes, because OpenGL may draw a thin pen with gaps
       around the corners */
    const unsigned thickness = Layout::ScalePenWidth(1);
    const unsigned corner = GetCorner(rc);
    DrawBox(canvas, rc.WithPadding(thickness), row_color,
            corner - std::min(corner, 2 * thickness));
  } else
    canvas.SetTextColor(colored ? look.list.badge.text_color : row_color);

  canvas.Select(font);
  canvas.SetBackgroundTransparent();
  canvas.DrawClippedText({
      rc.left + (int)Layout::VptScale(HORIZONTAL_PADDING_PT),
      rc.top + ((int)rc.GetHeight() - (int)font.GetHeight()) / 2,
    }, rc, text);

  canvas.SetTextColor(text_color);
}
