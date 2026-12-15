// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Form/CheckBox.hpp"
#include "Look/DialogLook.hpp"
#include "ui/window/Window.hpp"
#include "ui/canvas/Canvas.hpp"
#include "ui/event/KeyCode.hpp"
#include "Screen/Layout.hpp"
#include "Form/Button.hpp"
#include "Renderer/ButtonRenderer.hpp"
#include "Renderer/ToggleRenderer.hpp"
#include "Asset.hpp"
#include "util/Macros.hpp"

void
DrawCheckBox(Canvas &canvas, const DialogLook &look,
             const PixelRect &box_rc,
             bool checked, bool focused, bool pressed,
             bool enabled) noexcept
{
  const auto &cb_look = look.check_box;

  const auto &state_look = enabled
    ? (pressed
       ? cb_look.pressed
       : (focused
          ? cb_look.focused
          : cb_look.standard))
    : cb_look.disabled;

  /* two filled rectangles like the face of a button, whose outline
     does not wobble around the corners */
  const unsigned diameter = ButtonFrameRenderer::GetCornerDiameter(box_rc);
  const unsigned border = Layout::ScaleFinePenWidth(1);

  PixelRect inner = box_rc;
  inner.Grow(-(int)border);

  canvas.SelectNullPen();
  canvas.Select(state_look.border_brush);
  canvas.DrawRoundRectangle(box_rc, PixelSize{diameter});

  if (inner.left < inner.right && inner.top < inner.bottom) {
    canvas.Select(state_look.box_brush);
    canvas.DrawRoundRectangle(inner,
                              PixelSize{diameter > 2 * border
                                        ? diameter - 2 * border
                                        : 2});
  }

  unsigned box_size = box_rc.right - box_rc.left;
  if (checked && box_size > 4) {
    canvas.Select(state_look.check_brush);
    canvas.SelectNullPen();

    BulkPixelPoint check_mark[] = {
      {-8, -2},
      {-3, 6},
      {7, -9},
      {8, -5},
      {-3, 9},
      {-9, 2},
    };

    int center_x = (box_rc.left + box_rc.right) / 2;
    int center_y = (box_rc.top + box_rc.bottom) / 2;

    for (auto &p : check_mark) {
      p.x = (p.x * (int)box_size) / 24 + center_x;
      p.y = (p.y * (int)box_size) / 24 + center_y;
    }

    canvas.DrawPolygon(check_mark, ARRAY_SIZE(check_mark));
  }
}

void
CheckBoxControl::Create(ContainerWindow &parent, const DialogLook &_look,
                        std::string::const_pointer _caption,
                        const PixelRect &rc,
                        const WindowStyle style,
                        Callback _callback) noexcept
{
  checked = dragging = pressed = false;
  look = &_look;
  caption = _caption;

  callback = std::move(_callback);

  PaintWindow::Create(parent, rc, style);
}

void
CheckBoxControl::CreateInDialogForm(ContainerWindow &parent,
                                    const DialogLook &look,
                                    std::string::const_pointer caption,
                                    const PixelRect &rc,
                                    Callback callback) noexcept
{
  WindowStyle style;
  style.Hide();
  style.TabStop();
  Create(parent, look, caption, rc, style, std::move(callback));
}

unsigned
CheckBoxControl::GetMinimumWidth(const DialogLook &look, unsigned height,
                                 std::string::const_pointer caption,
                                 bool as_switch) noexcept
{
  const unsigned padding = Layout::GetTextPadding();
  const unsigned box_width = as_switch
    ? ToggleWidth(ToggleHeight(height))
    : height;
  return 3 * padding + box_width + look.check_box.font->TextSize(caption).width;
}

void
CheckBoxControl::SetState(bool value)
{
  if (value == checked)
    return;

  checked = value;
  Invalidate();
}

void
CheckBoxControl::SetPressed(bool value)
{
  if (value == pressed)
    return;

  pressed = value;
  Invalidate();
}

bool
CheckBoxControl::OnClicked() noexcept
{
  if (callback) {
    callback(GetState());
    return true;
  }

  return false;
}

bool
CheckBoxControl::OnKeyCheck(unsigned key_code) const noexcept
{
  switch (key_code) {
  case KEY_RETURN:
    return true;

  default:
    return false;
  }
}

bool
CheckBoxControl::OnKeyDown(unsigned key_code) noexcept
{
  switch (key_code) {
  case KEY_RETURN:
  case KEY_SPACE:
    SetState(!GetState());
    OnClicked();
    return true;
  }

  return PaintWindow::OnKeyDown(key_code);
}

bool
CheckBoxControl::OnMouseMove(PixelPoint p, unsigned keys) noexcept
{
  if (dragging) {
    SetPressed(IsInside(p));
    return true;
  } else
    return PaintWindow::OnMouseMove(p, keys);
}

bool
CheckBoxControl::OnMouseDown([[maybe_unused]] PixelPoint p) noexcept
{
  if (IsTabStop())
    SetFocus();

#ifdef HAVE_VIBRATOR
  PlayHapticFeedback(HapticFeedbackType::PRESS);
#endif

  SetPressed(true);
  SetCapture();
  dragging = true;
  return true;
}

bool
CheckBoxControl::OnMouseUp([[maybe_unused]] PixelPoint p) noexcept
{
  if (!dragging)
    return true;

  dragging = false;
  ReleaseCapture();

  if (!pressed)
    return true;

  SetPressed(false);
  SetState(!GetState());
  OnClicked();
  return true;
}

void
CheckBoxControl::OnSetFocus() noexcept
{
  PaintWindow::OnSetFocus();
  Invalidate();
}

void
CheckBoxControl::OnKillFocus() noexcept
{
  PaintWindow::OnKillFocus();
  Invalidate();
}

void
CheckBoxControl::OnCancelMode() noexcept
{
  dragging = false;
  SetPressed(false);

  PaintWindow::OnCancelMode();
}

void
CheckBoxControl::OnPaint(Canvas &canvas) noexcept
{
  const auto &cb_look = look->check_box;

  const bool focused = HasCursorKeys() && HasFocus();

  if (focused)
    canvas.Clear(cb_look.focus_background_brush);

  const auto &state_look = IsEnabled()
    ? (pressed
       ? cb_look.pressed
       : (focused
          ? cb_look.focused
          : cb_look.standard))
    : cb_look.disabled;

  const unsigned padding = Layout::GetTextPadding();
  const unsigned height = canvas.GetHeight();

  if (as_switch) {
    const int switch_height = ToggleHeight(height);

    PixelRect switch_rc;
    switch_rc.left = (int)padding;
    switch_rc.top = ((int)height - switch_height) / 2;
    switch_rc.right = switch_rc.left + ToggleWidth(switch_height);
    switch_rc.bottom = switch_rc.top + switch_height;

    DrawToggle(canvas, switch_rc, checked, *look,
               focused
               ? look->focused.background_color
               : look->background_color,
               state_look.text_color);

    canvas.Select(*cb_look.font);
    canvas.SetTextColor(state_look.text_color);
    canvas.SetBackgroundTransparent();
    canvas.DrawText({switch_rc.right + 2 * (int)padding,
                     ((int)height - (int)cb_look.font->GetHeight()) / 2},
                    caption.c_str());
    return;
  }

  const unsigned width = canvas.GetWidth();
  const unsigned limit = width < height ? width : height;
  /* Unsigned wrap here scales the check mark to the whole screen. */
  const unsigned size = limit > 2 * padding ? limit - 2 * padding : 0;

  PixelRect box_rc;
  box_rc.left = (int)padding;
  box_rc.top = (int)padding;
  box_rc.right = box_rc.left + (int)size;
  box_rc.bottom = box_rc.top + (int)size;
  DrawCheckBox(canvas, *look, box_rc, checked, focused, pressed, IsEnabled());

  canvas.Select(*cb_look.font);
  canvas.SetTextColor(state_look.text_color);
  canvas.SetBackgroundTransparent();

  const PixelPoint caption_position((int)height + 2 * (int)padding,
                                    ((int)height - (int)cb_look.font->GetHeight()) / 2);
  canvas.DrawText(caption_position, caption.c_str());
}
