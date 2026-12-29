// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "BadgeRenderer.hpp"
#include "Asset.hpp"
#include "Look/DialogLook.hpp"
#include "Screen/Layout.hpp"
#include "ui/canvas/Brush.hpp"
#include "ui/canvas/Canvas.hpp"
#include "ui/canvas/Font.hpp"
#include "util/Compiler.h"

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
    break;

  case BadgeStyle::NEUTRAL:
    return look.list.badge.neutral;

  case BadgeStyle::SUCCESS:
    return look.list.badge.success;

  case BadgeStyle::WARNING:
    return look.list.badge.warning;

  case BadgeStyle::DANGER:
    return look.list.badge.danger;

  case BadgeStyle::COUNT:
    gcc_unreachable();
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
          const PixelRect &rc, const char *text, BadgeStyle style,
          unsigned progress_percent, bool keep_style) noexcept
{
  const Color row_text_color = canvas.GetTextColor();
  const bool neutral = style == BadgeStyle::NEUTRAL;

  if (!HasColors()) {
    /* no shades, because dithering them would blur the small text */
    const Color row_color = row_text_color == COLOR_WHITE
      ? COLOR_BLACK : COLOR_WHITE;
    DrawBadgeBox(canvas, rc, row_text_color);

    if (neutral) {
      const unsigned thickness = Layout::ScalePenWidth(1);
      const unsigned corner = GetCorner(rc);
      DrawBox(canvas, rc.WithPadding(thickness), row_color,
              corner - std::min(corner, 2 * thickness));
    } else
      canvas.SetTextColor(row_color);
  } else if (neutral) {
    DrawBadgeBox(canvas, rc, look.list.badge.neutral);

    if (progress_percent > 0) {
      /* not narrower than its own rounded corners */
      PixelRect filled = rc;
      filled.right = rc.left +
        std::clamp(rc.GetWidth() * progress_percent / 100,
                   std::min(GetCorner(rc), rc.GetWidth()), rc.GetWidth());
      DrawBadgeBox(canvas, filled, look.list.badge.progress);
    }

    canvas.SetTextColor(look.list.badge.neutral_text_color);
  } else if (canvas.GetBackgroundColor() == look.list.background_color) {
    DrawBadgeBox(canvas, rc, GetFillColor(look, style));
    canvas.SetTextColor(look.list.badge.text_color);
  } else if (keep_style) {
    /* the fill can match the selection; keep a contrasting outline */
    const unsigned thickness = Layout::ScalePenWidth(1);
    DrawBadgeBox(canvas, rc, row_text_color);
    DrawBadgeBox(canvas, rc.WithPadding(thickness),
                 GetFillColor(look, style));
    canvas.SetTextColor(look.list.badge.text_color);
  } else {
    DrawBadgeBox(canvas, rc, row_text_color);
    canvas.SetTextColor(canvas.GetBackgroundColor());
  }

  canvas.Select(font);
  canvas.SetBackgroundTransparent();
  canvas.DrawClippedText({
      rc.left + (int)Layout::VptScale(HORIZONTAL_PADDING_PT),
      rc.top + ((int)rc.GetHeight() - (int)font.GetHeight()) / 2,
    }, rc, text);

  canvas.SetTextColor(row_text_color);
}
