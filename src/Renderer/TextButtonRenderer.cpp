// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TextButtonRenderer.hpp"
#include "ui/canvas/Canvas.hpp"
#include "Screen/Layout.hpp"
#include "Look/ButtonLook.hpp"

unsigned
TextButtonRenderer::GetMinimumButtonWidth(const ButtonLook &look,
                                          std::string_view caption) noexcept
{
  return 2 * (ButtonFrameRenderer::GetMargin() + Layout::GetTextPadding())
    + look.font->TextSize(caption).width;
}

static unsigned
IconWidth(const Font &font) noexcept
{
  return font.GetHeight() + Layout::GetTextPadding();
}

inline void
TextButtonRenderer::DrawCaption(Canvas &canvas,
                                PixelRect rc,
                                ButtonState state) const noexcept
{
  const ButtonLook &look = GetLook();

  canvas.SetBackgroundTransparent();

  switch (state) {
  case ButtonState::DISABLED:
    canvas.SetTextColor(look.disabled.color);
    break;

  case ButtonState::FOCUSED:
    canvas.SetTextColor(look.focused.foreground_color);
    break;

  case ButtonState::PRESSED:
    canvas.SetTextColor(look.focused.pressed_foreground_color);
    break;

  case ButtonState::SELECTED:
    canvas.SetTextColor(look.focused.pressed_foreground_color);
    break;

  case ButtonState::ENABLED:
    canvas.SetTextColor(look.standard.foreground_color);
    break;
  }

  canvas.Select(*look.font);

  if (icon != SymbolRenderer::Icon::NONE) {
    const unsigned size       = look.font->GetHeight();
    const unsigned icon_width = IconWidth(*look.font);
    const unsigned width =
      icon_width + look.font->TextSize(GetCaption()).width;
    /* A narrow button must still show the action's label. */
    if (rc.GetWidth() >= width && rc.GetHeight() >= size) {
      const int left = rc.left + int((rc.GetWidth() - width) / 2);
      const int top  = rc.top + int((rc.GetHeight() - size) / 2);
      canvas.SelectNullPen();
      canvas.Select(Brush(canvas.GetTextColor()));
      SymbolRenderer::DrawIcon(
        canvas, {left, top, left + int(size), top + int(size)}, icon);
      rc.left += int(icon_width);
    }
  }

  text_renderer.Draw(canvas, rc, GetCaption());
}

unsigned
TextButtonRenderer::GetMinimumButtonWidth() const noexcept
{
  const auto &look = GetLook();
  return GetMinimumButtonWidth(look, GetCaption()) +
         (icon == SymbolRenderer::Icon::NONE ? 0 : IconWidth(*look.font));
}

void
TextButtonRenderer::DrawButton(Canvas &canvas, const PixelRect &rc,
                               ButtonState state) const noexcept
{
  frame_renderer.DrawButton(canvas, rc, state);

  if (!caption.empty())
    DrawCaption(canvas, frame_renderer.GetDrawingRect(rc, state),
                state);
}

