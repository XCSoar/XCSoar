// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "InfoBoxWindow.hpp"
#include "InfoBoxSettings.hpp"
#include "Border.hpp"
#include "Look/InfoBoxLook.hpp"
#include "Look/Colors.hpp"
#include "Input/InputEvents.hpp"
#include "Renderer/GlassRenderer.hpp"
#include "Renderer/UnitSymbolRenderer.hpp"
#include "Screen/Layout.hpp"
#include "ui/canvas/Canvas.hpp"
#include "ui/event/KeyCode.hpp"
#include "Dialogs/dlgInfoBoxAccess.hpp"
#include "InfoBoxes/InfoBoxManager.hpp"
#include "InfoBoxes/InfoBoxArrange.hpp"
#include "InfoBoxes/InfoBoxLayout.hpp"
#include "Form/Button.hpp"
#include "Asset.hpp"
#include "Hardware/CPU.hpp"

#ifdef ENABLE_OPENGL
#include "ui/canvas/custom/Cache.hpp"
#endif

#include <algorithm>

/** timeout of infobox focus */
static constexpr std::chrono::steady_clock::duration FOCUS_TIMEOUT_MAX = std::chrono::seconds(20);

/**
 * Still press that arms arrange-on-lift.  The timer does not open
 * arrange; lift-off does.
 */
static constexpr auto REORDER_DELAY = InfoBoxArrange::LONG_PRESS;

InfoBoxWindow::InfoBoxWindow(ContainerWindow &parent, PixelRect rc,
                             unsigned border_flags,
                             const InfoBoxSettings &_settings,
                             const InfoBoxLook &_look,
                             unsigned _id,
                             WindowStyle style)
  :settings(_settings), look(_look),
   border_kind(border_flags),
   id(_id)
{
  data.Clear();

  Create(parent, rc, style);
}

void
InfoBoxWindow::SetTitle(const char *_title)
{
  data.SetTitle(_title);
  Invalidate(title_rect);
}

#ifdef ENABLE_OPENGL
void
InfoBoxWindow::DrawOwnedText(Canvas &canvas, PixelPoint p,
                             PixelSize clip, const Font &font,
                             std::string_view text,
                             OwnedText &owned) noexcept
{
  if (text.empty()) {
    owned.Clear();
    return;
  }

  const unsigned generation = TextCache::GetGeneration();
  if (owned.texture == nullptr ||
      owned.font != &font ||
      owned.text != text ||
      owned.generation != generation) {
    owned.Clear();
    owned.texture = TextCache::CreateTexture(font, text);
    if (owned.texture == nullptr)
      return;

    owned.font = &font;
    owned.text = text;
    owned.generation = generation;
  }

  canvas.DrawAlphaTexture(p, clip, *owned.texture);
}
#endif

void
InfoBoxWindow::PaintTitle(Canvas &canvas)
{
  if (data.title.empty())
    return;

  if (settings.border_style == InfoBoxSettings::BorderStyle::SHADED)
    canvas.DrawFilledRectangle(title_rect, look.caption_background_color);

  const bool is_selected = HasFocus() || dragging || force_draw_selector;
  if (is_selected)
    canvas.SetTextColor(look.title.fg_color);
  else
    canvas.SetTextColor(look.GetTitleColor(data.title_color));

  const Font &font = is_selected ? look.title_font_bold : look.title_font;
  canvas.Select(font);

  PixelSize tsize = canvas.CalcTextSize(data.title);

  int halftextwidth = (title_rect.left + title_rect.right - (int)tsize.width) / 2;
  int x = std::max(1, title_rect.left + halftextwidth);
  int y = title_rect.top;

#ifdef ENABLE_OPENGL
  DrawOwnedText(canvas, {x, y},
                {canvas.GetWidth() - x, canvas.GetHeight() - y},
                font, data.title, title_text);
#else
  canvas.TextAutoClipped({x, y}, data.title);
#endif

  if (settings.border_style == InfoBoxSettings::BorderStyle::TAB &&
      halftextwidth > Layout::Scale(3)) {

    const auto pad = Layout::Scale(2);
    const auto text_pad = Layout::GetTextPadding()*2;

    int ytop = title_rect.top + font.GetCapitalHeight() / 2;
    int ytopedge = ytop + pad;
    int ybottom = title_rect.top + Layout::Scale(6)
      + font.GetCapitalHeight();

    canvas.Select(look.border_pen);

    BulkPixelPoint tab[8];
    tab[0].x = tab[1].x = title_rect.left;
    tab[0].y = tab[7].y = ybottom;
    tab[2].x = title_rect.left + pad;
    tab[2].y = tab[5].y = tab[3].y = tab[4].y = ytop;
    tab[1].y = tab[6].y = ytopedge;
    tab[5].x = title_rect.right - pad;
    tab[6].x = tab[7].x = title_rect.right;
    tab[3].x = title_rect.left + halftextwidth - text_pad;
    tab[4].x = title_rect.right - halftextwidth + text_pad;

    canvas.DrawPolyline(tab, 4);
    canvas.DrawPolyline(tab + 4, 4);
  }
}

void
InfoBoxWindow::PaintValue(Canvas &canvas, [[maybe_unused]] Color background_color)
{
  if (data.value.empty())
    return;

  canvas.SetTextColor(look.GetValueColor(data.value_color));

  const Font *value_font = &look.value_font;
  canvas.Select(*value_font);
  int ascent_height = value_font->GetAscentHeight();

  PixelSize value_size = canvas.CalcTextSize(data.value);
  if (unsigned(value_size.width + unit_width) > value_rect.GetWidth()) {
    value_font = &look.small_value_font;
    canvas.Select(*value_font);
    ascent_height = value_font->GetAscentHeight();
    value_size = canvas.CalcTextSize(data.value);
  }

  const PixelSize value_unit_size = value_size + PixelSize{unit_width, 0u};

  auto value_p = value_rect.CenteredTopLeft(value_unit_size);
  if (value_p.x < 0)
    value_p.x = 0;

#ifdef ENABLE_OPENGL
  DrawOwnedText(canvas, value_p,
                {canvas.GetWidth() - value_p.x,
                 canvas.GetHeight() - value_p.y},
                *value_font, data.value, value_text);
#else
  canvas.TextAutoClipped(value_p, data.value);
#endif

  if (unit_width != 0) {
    const int unit_height =
      UnitSymbolRenderer::GetAscentHeight(look.unit_font, data.value_unit);

    const auto unit_p = value_p.At(value_size.width,
                                   ascent_height - unit_height);

    canvas.Select(look.unit_font);
    UnitSymbolRenderer::Draw(canvas, unit_p,
                             data.value_unit, look.unit_fraction_pen);
  }
}

void
InfoBoxWindow::PaintComment(Canvas &canvas)
{
  if (data.comment.empty())
    return;

  canvas.SetTextColor(look.GetCommentColor(data.comment_color));

  const Font &font = look.title_font;
  canvas.Select(font);

  PixelSize tsize = canvas.CalcTextSize(data.comment);

  int x = std::max(1,
                   (comment_rect.left + comment_rect.right - (int)tsize.width) / 2);
  int y = comment_rect.top;

#ifdef ENABLE_OPENGL
  DrawOwnedText(canvas, {x, y},
                {canvas.GetWidth() - x, canvas.GetHeight() - y},
                font, data.comment, comment_text);
#else
  canvas.TextAutoClipped({x, y}, data.comment);
#endif
}

void
InfoBoxWindow::Paint(Canvas &canvas)
{
  const bool is_selected = HasFocus() || dragging || force_draw_selector;
  const Color background_color = pressed
    ? look.pressed_background_color
    : (is_selected
       ? look.focused_background_color
       : look.background_color);
  
  const PixelRect rc = GetClientRect();
  if (settings.border_style == InfoBoxSettings::BorderStyle::GLASS)
    DrawGlassBackground(canvas, rc, background_color);
  else
    canvas.DrawFilledRectangle(rc, background_color);

  PaintLongPressGlow(canvas);

  if (data.GetCustom() && content) {
    /* if there's no comment, the content object may paint that area,
       too */
    const PixelRect &rc = data.comment.empty()
      ? value_and_comment_rect
      : value_rect;
    content->OnCustomPaint(canvas, rc);
  }

  canvas.SetBackgroundTransparent();

  PaintTitle(canvas);
  PaintComment(canvas);
  PaintValue(canvas, background_color);

  if (border_kind != 0) {
    canvas.Select(look.border_pen);

    const int width = canvas.GetWidth(),
      height = canvas.GetHeight();

    if (border_kind & BORDERTOP) {
      canvas.DrawExactLine({0, 0}, {width - 1, 0});
    }

    if (border_kind & BORDERRIGHT) {
      canvas.DrawExactLine({width - 1, 0}, {width - 1, height});
    }

    if (border_kind & BORDERBOTTOM) {
      canvas.DrawExactLine({0, height - 1}, {width - 1, height - 1});
    }

    if (border_kind & BORDERLEFT) {
      canvas.DrawExactLine({0, 0}, {0, height - 1});
    }
  }
}

void
InfoBoxWindow::SetContentProvider(std::unique_ptr<InfoBoxContent> _content)
{
  content = std::move(_content);
  if (content)
    content->SetSlot(id);

  ++content_serial;

  data.SetInvalid();
  Invalidate();
}

void
InfoBoxWindow::UpdateContent()
{
  if (!content)
    return;

  InfoBoxData old = data;
  content->Update(data);
  data.content_serial = content_serial;

  if (old.GetCustom() || data.GetCustom()) {
    if (!data.CompareCustom(old))
      Invalidate();
  } else {
#ifdef ENABLE_OPENGL
    if (!data.CompareTitle(old) || !data.CompareValue(old) ||
        !data.CompareComment(old))
      Invalidate();
#else
    if (!data.CompareTitle(old))
      Invalidate(title_rect);
    if (!data.CompareValue(old))
      Invalidate(value_rect);
    if (!data.CompareComment(old))
      Invalidate(comment_rect);
#endif

    unit_width = UnitSymbolRenderer::GetSize(look.unit_font,
                                             data.value_unit).width;
  }
}

void
InfoBoxWindow::ShowDialog()
{
  force_draw_selector = true;
  Invalidate();

  dlgInfoBoxAccessShowModeless(id, GetDialogContent());

  /* Layout may be reinitialised while the modal dialog runs (e.g. window
     resize), which destroys and recreates InfoBox windows. */
  if (InfoBoxManager::GetWindow(id) != this)
    return;

  force_draw_selector = false;
  Invalidate();

  FocusParent();
}

void
InfoBoxWindow::Activate() noexcept
{
  if (content != nullptr && content->HandleClick())
    return;

  if (GetDialogContent() != nullptr)
    ShowDialog();
}

void
InfoBoxWindow::FinishPress() noexcept
{
  long_press_timer.Cancel();

  const bool was_pressed = pressed;
  pressed = false;
  Invalidate();

  hold_timer.Cancel();
  fade_timer.Cancel();

  if (was_pressed && hold_armed) {
    hold_armed = false;
    long_press_pending = false;
    InfoBoxArrange::Begin(id);
  } else if (was_pressed && long_press_pending) {
    long_press_pending = false;
    InfoBoxManager::ClearFocusExcept(id);
    SetFocus();
    Activate();
  }
}

void
InfoBoxWindow::FocusNeighbour(int dx, int dy) noexcept
{
  const auto &layout = InfoBoxManager::layout;
  if (id >= layout.count)
    return;

  const int slot = InfoBoxArrange::FindNeighbour(layout.positions,
                                                 layout.count,
                                                 layout.positions[id].GetCenter(),
                                                 dx, dy);
  if (slot < 0)
    return;

  if (InfoBoxWindow *window = InfoBoxManager::GetWindow(slot))
    window->SetFocus();
}

const InfoBoxPanel *
InfoBoxWindow::GetDialogContent() const
{
  if (content)
    return content->GetDialogContent();

  return NULL;
}

void
InfoBoxWindow::OnDestroy() noexcept
{
  focus_timer.Cancel();
  long_press_timer.Cancel();
#ifdef ENABLE_OPENGL
  title_text.Clear();
  value_text.Clear();
  comment_text.Clear();
#endif
  PaintWindow::OnDestroy();
}

void
InfoBoxWindow::OnResize(PixelSize new_size) noexcept
{
  PaintWindow::OnResize(new_size);

  PixelRect rc = GetClientRect();

  if (border_kind & BORDERLEFT)
    rc.left += look.border_width;

  if (border_kind & BORDERRIGHT)
    rc.right -= look.border_width;

  if (border_kind & BORDERTOP)
    rc.top += look.border_width;

  if (border_kind & BORDERBOTTOM)
    rc.bottom -= look.border_width;

  title_rect = rc;
  title_rect.bottom = rc.top + look.title_font.GetHeight();

  comment_rect = rc;
  comment_rect.top = comment_rect.bottom - look.title_font.GetHeight();

  value_rect = rc;
  value_rect.top = title_rect.bottom;
  value_rect.bottom = comment_rect.top;

  value_and_comment_rect = value_rect;
  value_and_comment_rect.bottom = comment_rect.bottom;
}

bool
InfoBoxWindow::OnKeyDown(unsigned key_code) noexcept
{
  /* handle local hot key */

  switch (key_code) {
  case KEY_UP:
  case KEY_DOWN:
  case KEY_LEFT:
  case KEY_RIGHT: {
    focus_timer.Schedule(HasCursorKeys()
                         ? FOCUS_TIMEOUT_MAX
                         : std::chrono::milliseconds(1100));
    const int dx = key_code == KEY_RIGHT ? 1 :
                   key_code == KEY_LEFT ? -1 : 0;
    const int dy = key_code == KEY_DOWN ? 1 :
                   key_code == KEY_UP ? -1 : 0;
    FocusNeighbour(dx, dy);
    return true;
  }

  case KEY_RETURN:
    /* repeats while Enter is held must not restart the hold */
    if (enter_down || dragging)
      return true;

    enter_down = true;
    pressed = true;
    Invalidate();
    press_start = std::chrono::steady_clock::now();
    long_press_pending = true;
    long_press_timer.Schedule(REORDER_DELAY);
    hold_timer.Schedule(InfoBoxArrange::TAP);
    PlayHapticFeedback();
    focus_timer.Schedule(HasCursorKeys()
                         ? FOCUS_TIMEOUT_MAX
                         : std::chrono::milliseconds(1100));
    return true;

  case KEY_ESCAPE:
    focus_timer.Cancel();
    FocusParent();
    return true;
  }

  /* handle global hot key */

  if (InputEvents::ProcessKey(InputEvents::MODE_INFOBOX, key_code))
    return true;

  /* call super class */

  return PaintWindow::OnKeyDown(key_code);
}

bool
InfoBoxWindow::OnKeyUp(unsigned key_code) noexcept
{
  if (key_code != KEY_RETURN || !enter_down)
    return PaintWindow::OnKeyUp(key_code);

  enter_down = false;
  FinishPress();
  return true;
}

bool
InfoBoxWindow::OnMouseDown(PixelPoint p) noexcept
{
  if (enter_down) {
    enter_down = false;
    pressed = false;
    StopLongPress();
  }

  long_press_timer.Cancel();

  if (!dragging) {
    dragging = true;
    SetCapture();

    PlayHapticFeedback();

    pressed = true;
    Invalidate();

    press_point = p;
    press_start = std::chrono::steady_clock::now();
    long_press_pending = true;
    long_press_timer.Schedule(REORDER_DELAY);
    hold_timer.Schedule(InfoBoxArrange::TAP);
  }

  return true;
}

bool
InfoBoxWindow::OnMouseUp([[maybe_unused]] PixelPoint p) noexcept
{
  if (!dragging)
    return false;

  dragging = false;
  ReleaseCapture();
  FinishPress();
  return true;
}

bool
InfoBoxWindow::OnMouseDouble([[maybe_unused]] PixelPoint p) noexcept
{
  long_press_timer.Cancel();
  StopLongPress();
  return true;
}

bool
InfoBoxWindow::OnMouseMove(PixelPoint p, [[maybe_unused]] unsigned keys) noexcept
{
  if (dragging) {
    SetPressed(IsInside(p));
    if (!pressed) {
      long_press_timer.Cancel();
      StopLongPress();
    } else if (long_press_pending && !hold_armed) {
      /* slop before the hold is armed cancels it; after that,
         lift-off commits and sliding off the box cancels */
      if (InfoBoxArrange::PastTouchSlop(p, press_point)) {
        long_press_timer.Cancel();
        StopLongPress();
      }
    }
    return true;
  }

  return false;
}

void
InfoBoxWindow::OnPaintBuffer(Canvas &canvas) noexcept
{
  Paint(canvas);
}

void
InfoBoxWindow::OnCancelMode() noexcept
{
  if (dragging) {
    dragging = false;
    pressed = false;
    Invalidate();
    ReleaseCapture();
  }

  if (enter_down) {
    enter_down = false;
    pressed = false;
  }

  long_press_timer.Cancel();
  StopLongPress();

  PaintWindow::OnCancelMode();
}

void
InfoBoxWindow::OnSetFocus() noexcept
{
  InfoBoxManager::ClearFocusExcept(id);

  PaintWindow::OnSetFocus();

  focus_timer.Schedule(HasCursorKeys() ? FOCUS_TIMEOUT_MAX : std::chrono::milliseconds(1100));

  Invalidate();
}

void
InfoBoxWindow::OnKillFocus() noexcept
{
  PaintWindow::OnKillFocus();

  focus_timer.Cancel();

  if (enter_down) {
    enter_down = false;
    pressed = false;
    long_press_timer.Cancel();
    StopLongPress();
  }

  Invalidate();
}

void
InfoBoxWindow::StopLongPress() noexcept
{
  if (!long_press_pending && !hold_armed && !fade_timer.IsActive())
    return;

  long_press_pending = false;
  hold_armed = false;
  hold_timer.Cancel();
  fade_timer.Cancel();
  Invalidate();
}

void
InfoBoxWindow::OnHoldArmed() noexcept
{
  if (!long_press_pending)
    return;

  if (!HasEPaper() && !IsSlowCPU())
    fade_timer.Schedule(InfoBoxArrange::LONG_PRESS_FADE);
  Invalidate();
}

void
InfoBoxWindow::PaintLongPressGlow(Canvas &canvas) noexcept
{
  if (!long_press_pending && !hold_armed)
    return;

  const bool fade = !HasEPaper() && !IsSlowCPU() && !hold_armed;
  /* e-paper skips the fade, so a full box before the hold is armed
     would still be a short press */
  const unsigned t = fade
    ? InfoBoxArrange::LongPressFade(press_start)
    : hold_armed ? 256 : 0;
  /* inside the borders: they are drawn on top of the window edge, so
     the glow must not reach into the space they reserve */
  PixelRect rc = title_rect;
  rc.bottom = comment_rect.bottom;
  const int height = int(rc.GetHeight() * t / 256);
  if (height <= 0)
    return;

  PixelRect fill = rc;
  fill.top = fill.bottom - height;
  canvas.DrawFilledRectangle(fill, look.GetPreviewGlowColor());
}

void
InfoBoxWindow::OnLongPress() noexcept
{
  if (!long_press_pending)
    return;

  hold_timer.Cancel();
  fade_timer.Cancel();

  /* the hold is armed; lifting now opens arrange */
  hold_armed = true;
  PlayHapticFeedback(HapticFeedbackType::LONG_PRESS);
  Invalidate();
}
