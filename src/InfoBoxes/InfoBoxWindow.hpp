// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "InfoBoxes/Content/Base.hpp"
#include "ui/window/LazyPaintWindow.hpp"
#include "ui/event/PeriodicTimer.hpp"
#include "ui/event/Timer.hpp"
#include "Data.hpp"
#include "util/StaticString.hxx"

#ifdef ENABLE_OPENGL
#include "ui/canvas/opengl/Texture.hpp"
#endif

#include <chrono>
#include <memory>

struct InfoBoxSettings;
struct InfoBoxLook;
class Color;
class Canvas;
class Font;

class InfoBoxWindow : public LazyPaintWindow
{
  std::unique_ptr<InfoBoxContent> content;

  const InfoBoxSettings &settings;
  const InfoBoxLook &look;

  const unsigned border_kind;

  const unsigned id;

  /**
   * This value is an identifier for the #content field; it is
   * incremented each time a new #InfoBoxContent is installed.  It is
   * used to check whether a custom repaint is necessary.
   */
  unsigned content_serial;

  InfoBoxData data;

  bool dragging = false;

  /**
   * Is the mouse currently pressed inside this InfoBox?
   */
  bool pressed = false;

  /** Enter is down.  Release before the hold is armed runs the action. */
  bool enter_down = false;

  /**
   * draw the selector event if the InfoBox window is not the system focus
   */
  bool force_draw_selector = false;

  /**
   * A press is still down and has not become a drag.  Lift before
   * #hold_armed is a tap; lift after it opens arrange.
   */
  bool long_press_pending = false;

  /** the hold finished; the action waits for lift-off */
  bool hold_armed = false;

  /** where this press started, for the slop check */
  PixelPoint press_point{0, 0};

  /** when the long-press glow started */
  std::chrono::steady_clock::time_point press_start{};

  /** starts the fill once the press is past a tap */
  UI::Timer hold_timer{[this]{ OnHoldArmed(); }};

  /** fades the long-press fill while the hold is running */
  UI::PeriodicTimer fade_timer{[this]{ Invalidate(); }};

  /** a timer which returns keyboard focus back to the map window after a while */
  UI::Timer focus_timer{[this]{ FocusParent(); }};

  /**
   * Arms the hold while the press is still down.  Lift after that
   * opens arrange mode.
   */
  UI::Timer long_press_timer{[this]{ OnLongPress(); }};

  PixelRect title_rect;
  PixelRect value_rect;
  PixelRect comment_rect;
  PixelRect value_and_comment_rect;

  unsigned unit_width = 0;

#ifdef ENABLE_OPENGL
  /**
   * Text texture owned by this box so high-churn values do not thrash
   * the shared TextCache LRU used by map labels.
   */
  struct OwnedText {
    std::unique_ptr<GLTexture> texture;
    StaticString<32> text;
    const Font *font = nullptr;
    unsigned generation = 0;

    void Clear() noexcept {
      texture.reset();
      text.clear();
      font = nullptr;
      generation = 0;
    }
  };

  OwnedText title_text, value_text, comment_text;

  void DrawOwnedText(Canvas &canvas, PixelPoint p,
                     PixelSize clip, const Font &font,
                     std::string_view text,
                     OwnedText &owned) noexcept;
#endif

  /**
   * Paints the InfoBox title to the given canvas
   * @param canvas The canvas to paint on
   */
  void PaintTitle(Canvas &canvas);
  /**
   * Paints the InfoBox value to the given canvas
   * @param canvas The canvas to paint on
   */
  void PaintValue(Canvas &canvas, Color background_color);
  /**
   * Paints the InfoBox comment on the given canvas
   * @param canvas The canvas to paint on
   */
  void PaintComment(Canvas &canvas);
  /**
   * Paints the InfoBox with borders, title, comment and value
   */
  void Paint(Canvas &canvas);

public:
  void PaintInto(Canvas &dest, int xoff, int yoff,
                 unsigned width, unsigned height);

  /**
   * Sets the InfoBox title to the given Value
   * @param Value New value of the InfoBox title
   */
  void SetTitle(const char *title);

  const char* GetTitle() {
    return data.title;
  };

  /**
   * Constructor of the InfoBoxWindow class
   * @param Parent The parent ContainerWindow (usually MainWindow)
   */
  InfoBoxWindow(ContainerWindow &parent, PixelRect rc, unsigned border_flags,
                const InfoBoxSettings &settings, const InfoBoxLook &_look,
                unsigned id,
                WindowStyle style=WindowStyle());

  const InfoBoxLook &GetLook() const {
    return look;
  }

  void SetContentProvider(std::unique_ptr<InfoBoxContent> _content);

  [[nodiscard]] bool HasContent() const noexcept {
    return content != nullptr;
  }

  void UpdateContent();

private:
  void SetPressed(bool _pressed) {
    if (_pressed == pressed)
      return;

    pressed = _pressed;
    Invalidate();
  }

protected:
  void ShowDialog();

  /** Short press and Enter: the content action, if this box has one. */
  void Activate() noexcept;

  /** Lift or Enter release: arrange if the hold is armed, else the action. */
  void FinishPress() noexcept;

  /** Move focus to the nearest box in this screen direction. */
  void FocusNeighbour(int dx, int dy) noexcept;

public:
  [[gnu::pure]]
  const InfoBoxPanel *GetDialogContent() const;

  const PixelRect GetValueRect() const {
    return value_rect;
  }
  const PixelRect GetValueAndCommentRect() const {
    return value_and_comment_rect;
  }

private:
  void OnLongPress() noexcept;
  void OnHoldArmed() noexcept;
  void StopLongPress() noexcept;
  void PaintLongPressGlow(Canvas &canvas) noexcept;

protected:
  void OnDestroy() noexcept override;
  void OnResize(PixelSize new_size) noexcept override;
  void OnSetFocus() noexcept override;
  void OnKillFocus() noexcept override;
  void OnCancelMode() noexcept override;

  bool OnKeyDown(unsigned key_code) noexcept override;
  bool OnKeyUp(unsigned key_code) noexcept override;

  bool OnMouseDown(PixelPoint p) noexcept override;
  bool OnMouseUp(PixelPoint p) noexcept override;
  bool OnMouseDouble(PixelPoint p) noexcept override;
  bool OnMouseMove(PixelPoint p, unsigned keys) noexcept override;

  /* methods from class LazyPaintWindow */
  void OnPaintBuffer(Canvas &canvas) noexcept override;
};
