// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/window/PaintWindow.hpp"

#include <string>
#include <cassert>
#include <functional>

struct DialogLook;
class ContainerWindow;
class Canvas;
struct PixelRect;

/**
 * Draw the checkbox box and optional check mark into the given rectangle.
 * Reusable helper used by `CheckBoxControl::OnPaint` and list renderers.
 */
void DrawCheckBox(Canvas &canvas, const DialogLook &look,
                  const PixelRect &box_rc,
                  bool checked, bool focused, bool pressed,
                  bool enabled) noexcept;

/**
 * This class is used for creating buttons.
 */
class CheckBoxControl : public PaintWindow {
  bool checked, dragging, pressed;

  /** Draw a switch instead of a box? */
  bool as_switch = false;

  const DialogLook *look;
  std::string caption;

  using Callback = std::function<void(bool)>;
  Callback callback;

public:
  void Create(ContainerWindow &parent, const DialogLook &look,
              std::string::const_pointer caption,
              const PixelRect &rc,
              const WindowStyle style,
              Callback _callback) noexcept;

  /**
   * Same as @ref Create, but with the @c WindowStyle that dialog bottom
   * bars and configuration panels use (@c Hide + @c TabStop) — the pattern
   * used for the configuration dialog "Expert" check box and the quick
   * guide.
   */
  void CreateInDialogForm(ContainerWindow &parent, const DialogLook &look,
                          std::string::const_pointer caption, const PixelRect &rc,
                          Callback callback) noexcept;

  /**
   * Draw the switch of the settings lists instead of a box, for a
   * control next to such a list.
   */
  void SetAsSwitch() noexcept {
    as_switch = true;
  }

  /**
   * @param as_switch see SetAsSwitch()
   */
  [[gnu::pure]]
  static unsigned GetMinimumWidth(const DialogLook &look, unsigned height,
                                  std::string::const_pointer caption,
                                  bool as_switch=false) noexcept;

  /**
   * Set the function that will receive click events.
   */
  void SetCallback(Callback _callback) noexcept {
    assert(!_callback);

    callback = std::move(_callback);
  }

  bool GetState() const {
    return checked;
  }

  void SetState(bool value);

protected:
  void SetPressed(bool value);

  virtual bool OnClicked() noexcept;

  /* virtual methods from class Window */
  bool OnKeyCheck(unsigned key_code) const noexcept override;
  bool OnKeyDown(unsigned key_code) noexcept override;
  bool OnMouseMove(PixelPoint p, unsigned keys) noexcept override;
  bool OnMouseDown(PixelPoint p) noexcept override;
  bool OnMouseUp(PixelPoint p) noexcept override;
  void OnSetFocus() noexcept override;
  void OnKillFocus() noexcept override;
  void OnCancelMode() noexcept override;
  void OnPaint(Canvas &canvas) noexcept override;
};
