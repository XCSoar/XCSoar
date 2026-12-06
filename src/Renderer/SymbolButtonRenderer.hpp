// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ButtonRenderer.hpp"
#include "SymbolRenderer.hpp"
#include "util/StaticString.hxx"

/**
 * A #ButtonRenderer instance that renders a regular button frame and
 * a symbol.
 */
class SymbolButtonRenderer : public ButtonRenderer {
  ButtonFrameRenderer frame_renderer;

  const StaticString<16> caption;
  SymbolRenderer::Icon icon = SymbolRenderer::Icon::NONE;

  bool menu_scale;

  bool map_overlay;

public:
  enum class Style {
    DEFAULT,
    MENU,
    /** Rounded translucent face, the old map-label mark. */
    OVERLAY,
  };

  SymbolButtonRenderer(const ButtonLook &_look,
                       StaticString<64>::const_pointer _caption,
                       Style style=Style::DEFAULT) noexcept
    :frame_renderer(_look), caption(_caption),
     menu_scale(style == Style::MENU),
     map_overlay(style == Style::OVERLAY) {}

  SymbolButtonRenderer(const ButtonLook &_look,
                       SymbolRenderer::Icon _icon) noexcept
      : frame_renderer(_look), caption(""), icon(_icon), menu_scale(false),
        map_overlay(false)
  {
  }

  const ButtonLook &GetLook() const noexcept {
    return frame_renderer.GetLook();
  }

  StaticString<64>::const_pointer GetCaption() const noexcept {
    return caption;
  }

  void SetIcon(SymbolRenderer::Icon _icon) noexcept
  {
    icon = _icon;
  }

  void DrawButton(Canvas &canvas, const PixelRect &rc,
                  ButtonState state) const noexcept override;

  [[gnu::pure]]
  static bool IsSymbolCaption(const char *caption) noexcept;

private:
  void DrawSymbol(Canvas &canvas, PixelRect rc,
                  ButtonState state) const noexcept;
};
