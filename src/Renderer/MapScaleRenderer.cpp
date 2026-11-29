// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "MapScaleRenderer.hpp"
#include "Renderer/TextInBox.hpp"
#include "Asset.hpp"
#include "ui/canvas/Canvas.hpp"
#include "ui/canvas/Font.hpp"
#include "ui/canvas/Icon.hpp"
#include "Screen/Layout.hpp"
#include "Projection/WindowProjection.hpp"
#include "Look/OverlayLook.hpp"
#include "util/StaticString.hxx"
#include "util/StringBuffer.hxx"
#include "Formatter/UserUnits.hpp"
#include "Math/Angle.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>

unsigned
GetMapScaleBandHeight(const Font &font) noexcept
{
  /* one padding, split above and below the text */
  return font.GetHeight() + Layout::GetTextPadding();
}

/** Black ink on a light fill, white ink on a dark one. */
static Color
LabelInk(Color fill) noexcept
{
#ifdef GREYSCALE
  /* memory canvas greyscale has no channels; mid grey is 128 */
  return fill.GetLuminosity() > 128 ? COLOR_BLACK : COLOR_WHITE;
#else
  const unsigned sum = unsigned(fill.Red()) + fill.Green() + fill.Blue();
  return sum > 384 ? COLOR_BLACK : COLOR_WHITE;
#endif
}

/**
 * On a monochrome display a light fill becomes white and a dark fill
 * black, so any caller colour still reads.
 */
static Color
LabelFill(Color fill) noexcept
{
  if (HasColors() && !IsDithered())
    return fill;

  return LabelInk(fill) == COLOR_BLACK ? COLOR_WHITE : COLOR_BLACK;
}

/** Icon width plus one padding, or just the padding when there is no icon. */
static unsigned
IconSlot(const MaskedIcon *icon, unsigned icon_px,
         unsigned padding) noexcept
{
  return icon == nullptr
    ? padding
    : icon->GetScaledSize(icon_px).width + padding;
}

/**
 * Black icon, white ring, matching outlined text. E-paper keeps the
 * black icon. @p at is the same point MaskedIcon::Draw() takes.
 */
static void
DrawOutlinedIcon(Canvas &canvas, const MaskedIcon &icon,
                 PixelPoint at, unsigned icon_px) noexcept
{
  if (HasEPaper() || IsDithered()) {
    canvas.SetTextColor(COLOR_BLACK);
    icon.Draw(canvas, at, icon_px);
    return;
  }

  /* same ring as RenderShadowedText */
  const unsigned halo = std::max(1u, canvas.GetFontHeight() / 12u);
  const unsigned n = std::clamp(4u * halo, 8u, 16u);

  canvas.SetTextColor(COLOR_WHITE);
  for (unsigned i = 0; i < n; ++i) {
    const auto [sin, cos] =
      (Angle::FullCircle() * (double(i) / n)).SinCos();
    icon.Draw(canvas,
              {at.x + (int)lround(cos * halo),
               at.y + (int)lround(sin * halo)},
              icon_px);
  }

  canvas.SetTextColor(COLOR_BLACK);
  icon.Draw(canvas, at, icon_px);
}

static void
DrawSlotIcon(Canvas &canvas, const MaskedIcon &icon,
             int slot_left, unsigned slot,
             int top, unsigned height, unsigned icon_px,
             bool outlined) noexcept
{
  const PixelSize scaled = icon.GetScaledSize(icon_px);
  const PixelPoint at{
    slot_left + (int(slot) - int(scaled.width)) / 2,
    top + (int(height) - int(scaled.height)) / 2,
  };

  if (outlined)
    DrawOutlinedIcon(canvas, icon, at, icon_px);
  else
    icon.Draw(canvas, at, icon_px);
}

static unsigned
MapLabelWidth(Canvas &canvas, const Font &font,
              const MapLabel &label) noexcept
{
  canvas.Select(font);

  const unsigned padding = Layout::GetTextPadding();
  const unsigned icon_px = font.GetHeight();
  const unsigned lead = IconSlot(label.icon, icon_px, padding);
  /* text sits one padding past an icon, and against the padding when
     there is none */
  const unsigned before_text = label.icon != nullptr ? lead + padding : lead;
  const unsigned trail = label.right_icon == nullptr
    ? 0
    : label.right_icon->GetScaledSize(icon_px).width + padding;
  return before_text + canvas.CalcTextSize(label.text).width + padding + trail;
}

static unsigned
MapLabelRowWidth(Canvas &canvas, const Font &font,
                 const MapLabelList &list) noexcept
{
  const unsigned gap = Layout::GetTextPadding() * 2;
  unsigned width = 0;

  for (const MapLabel &item : list) {
    if (width != 0)
      width += gap;
    width += MapLabelWidth(canvas, font, item);
  }

  return width;
}

/** @p item plus the row gap fits in @p rc. */
static bool
FitsOnRow(Canvas &canvas, const Font &font,
          const MapLabelList &list, const PixelRect &rc,
          const MapLabel &item) noexcept
{
  const unsigned gap = Layout::GetTextPadding() * 2;
  return MapLabelRowWidth(canvas, font, list) + gap
         + MapLabelWidth(canvas, font, item)
         <= unsigned(rc.GetWidth());
}

static bool
AppendIfFits(MapLabelList &list, Canvas &canvas, const Font &font,
             const PixelRect &rc, const MapLabel &item) noexcept
{
  if (!FitsOnRow(canvas, font, list, rc, item))
    return false;

  if (!list.checked_append(item)) {
    assert(false);
    return false;
  }

  return true;
}

PixelRect
DrawMapLabel(Canvas &canvas, const Font &font,
            int left, int bottom, const MapLabel &label,
            bool outlined) noexcept
{
  canvas.Select(font);

  const PixelSize text = canvas.CalcTextSize(label.text);
  const unsigned padding = Layout::GetTextPadding();
  const unsigned height = GetMapScaleBandHeight(font);
  const unsigned icon_px = font.GetHeight();
  const unsigned lead = IconSlot(label.icon, icon_px, padding);
  /* text sits one padding past an icon, and against the padding when
     there is none */
  const unsigned before_text = label.icon != nullptr ? lead + padding : lead;
  const unsigned trail = label.right_icon == nullptr
    ? 0
    : label.right_icon->GetScaledSize(icon_px).width + padding;

  PixelRect rc;
  rc.left = left;
  rc.bottom = bottom;
  rc.top = bottom - int(height);
  rc.right = left + int(before_text + text.width + padding + trail);

  /* A warning colour stays a filled label. */
  const bool draw_outlined = outlined && label.fill == COLOR_WHITE;

  if (!draw_outlined) {
    /* white stays translucent; a warning or an error is opaque */
    const bool solid = label.fill != COLOR_WHITE;
    const Color ink = LabelInk(label.fill);
    DrawRoundedLabel(canvas, rc, 0xff, LabelFill(label.fill), solid);
    canvas.SetTextColor(ink);
  }

  if (label.icon != nullptr)
    DrawSlotIcon(canvas, *label.icon, rc.left, lead,
                 rc.top, height, icon_px, draw_outlined);
  if (label.right_icon != nullptr)
    DrawSlotIcon(canvas, *label.right_icon, rc.right - int(trail), trail,
                 rc.top, height, icon_px, draw_outlined);

  const PixelPoint text_at{
    rc.left + int(before_text),
    rc.top + (int(height) - int(text.height)) / 2,
  };
  if (draw_outlined)
    RenderShadowedText(canvas, label.text, text_at, false);
  else {
    canvas.SetBackgroundTransparent();
    canvas.DrawText(text_at, label.text);
  }
  return rc;
}

int
DrawMapLabelRow(Canvas &canvas, const Font &font,
               int left, int bottom,
               const MapLabelList &list,
               bool outlined,
               int right_limit) noexcept
{
  const int gap = int(Layout::GetTextPadding()) * 2;
  int right = left;

  for (const MapLabel &item : list) {
    if (left + int(MapLabelWidth(canvas, font, item)) > right_limit)
      break;

    right = DrawMapLabel(canvas, font, left, bottom, item, outlined).right;
    left = right + gap;
  }

  return right;
}

static bool
AppendMapScale(MapLabelList &list,
               StaticString<80> &range,
               BasicStringBuffer<char, 32> &contour,
               Canvas &canvas,
               const WindowProjection &projection,
               const PixelRect &rc,
               const OverlayLook &look,
               unsigned contour_spacing_m) noexcept
{
  if (!projection.IsValid())
    return false;

  const Font &font = *look.overlay_font;
  canvas.Select(font);
  FormatUserMapScale(projection.GetScreenWidthMeters(),
                     range.buffer(), true);

  const MapLabel range_label{
    range.c_str(),
    &look.map_scale_left_icon,
    COLOR_WHITE,
    &look.map_scale_right_icon,
  };
  /* the whole scale label, icons included, not only the digits */
  if (MapLabelWidth(canvas, font, range_label) > unsigned(rc.GetWidth()))
    return false;

  if (!list.checked_append(range_label)) {
    assert(false);
    return false;
  }

  if (contour_spacing_m != 0) {
    FormatUserAltitude(double(contour_spacing_m), contour.data());
    const MapLabel contour_label{
      contour.c_str(),
      &look.contour_spacing_icon,
    };
    if (FitsOnRow(canvas, font, list, rc, contour_label) &&
        !list.checked_append(contour_label)) {
      assert(false);
      return false;
    }
  }

  return true;
}

unsigned
GetMapScaleAndTitleClearance(const Font &font) noexcept
{
  /* scale label, a gap, the title label, a gap for the condition stack */
  const unsigned band = GetMapScaleBandHeight(font);
  const unsigned gap = Layout::GetTextPadding();
  return band + 1 + gap + band + gap;
}

enum class ScaleRow {
  HIDDEN,
  DRAWN,
  WITH_EXTRA,
};

/** Scale, then contour, then @p tail, then @p extra, each when it fits. */
static ScaleRow
BuildMapScaleRow(MapLabelList &list,
                 StaticString<80> &range,
                 BasicStringBuffer<char, 32> &contour,
                 Canvas &canvas,
                 const WindowProjection &projection,
                 const PixelRect &rc,
                 const OverlayLook &look,
                 unsigned contour_spacing_m,
                 const MapLabel *tail,
                 const MapLabel *extra) noexcept
{
  if (!AppendMapScale(list, range, contour, canvas, projection, rc,
                      look, contour_spacing_m))
    return ScaleRow::HIDDEN;

  const Font &font = *look.overlay_font;
  if (tail != nullptr)
    AppendIfFits(list, canvas, font, rc, *tail);

  if (extra != nullptr &&
      AppendIfFits(list, canvas, font, rc, *extra))
    return ScaleRow::WITH_EXTRA;

  return ScaleRow::DRAWN;
}

int
RenderMapScale(Canvas &canvas,
               const WindowProjection& projection,
               const PixelRect &rc,
               const OverlayLook &look,
               unsigned contour_spacing_m,
               const MapLabel *tail,
               bool outlined,
               const MapLabel *extra)
{
  StaticString<80> range;
  BasicStringBuffer<char, 32> contour;
  MapLabelList list;

  if (BuildMapScaleRow(list, range, contour, canvas, projection, rc,
                       look, contour_spacing_m, tail, extra)
      == ScaleRow::HIDDEN)
    return rc.left;

  return DrawMapLabelRow(canvas, *look.overlay_font,
                        rc.left, rc.bottom - 1, list, outlined);
}

bool
MapScaleHasRoom(Canvas &canvas,
                const WindowProjection &projection,
                const PixelRect &rc,
                const OverlayLook &look,
                unsigned contour_spacing_m,
                const MapLabel *tail,
                const MapLabel &extra) noexcept
{
  StaticString<80> range;
  BasicStringBuffer<char, 32> contour;
  MapLabelList list;
  return BuildMapScaleRow(list, range, contour, canvas, projection, rc,
                          look, contour_spacing_m, tail, &extra)
         == ScaleRow::WITH_EXTRA;
}
