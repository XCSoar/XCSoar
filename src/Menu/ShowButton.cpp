// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ShowButton.hpp"
#include "MainWindow.hpp"
#include "Renderer/ButtonRenderer.hpp"
#include "Renderer/SymbolButtonRenderer.hpp"
#include "Renderer/TextInBox.hpp"
#include "Look/ButtonLook.hpp"
#include "Input/InputEvents.hpp"
#include "PageActions.hpp"
#include "Asset.hpp"

#include <memory>

#ifdef ANDROID
#include "Hardware/RotateDisplay.hpp"
#include "DisplayOrientation.hpp"
#include "Android/Main.hpp"
#include "Android/NativeView.hpp"
#include "java/Global.hxx"
#endif

/**
 * Map overlay buttons (menu, QuickMenu, zoom) are hidden on special
 * pages; see PageActions::AllowMapOverlayButtons().
 */
static void
DrawMapOverlayFrame(Canvas &canvas, const PixelRect &rc,
                    ButtonState state) noexcept
{
  /* Pressed and focused become opaque so the click reads. On a
     monochrome panel that is a black face; the symbol is drawn white. */
  const bool pressed = state == ButtonState::PRESSED ||
                       state == ButtonState::FOCUSED ||
                       state == ButtonState::SELECTED;
  if (IsDithered() || !HasColors())
    DrawRoundedLabel(canvas, rc, 0xff,
                     pressed ? COLOR_BLACK : COLOR_WHITE);
  else
    DrawRoundedLabel(canvas, rc, 0xff, COLOR_WHITE, pressed);
}

class ShowMapOverlayButtonRenderer : public ButtonRenderer {
  std::unique_ptr<ButtonRenderer> inner;

public:
  explicit ShowMapOverlayButtonRenderer(std::unique_ptr<ButtonRenderer> _inner) noexcept
    :inner(std::move(_inner)) {}

  unsigned GetMinimumButtonWidth() const noexcept override {
    return inner->GetMinimumButtonWidth();
  }

  void DrawButton(Canvas &canvas, const PixelRect &rc,
                  ButtonState state) const noexcept override {
    if (!PageActions::AllowMapOverlayButtons())
      return;

    DrawMapOverlayFrame(canvas, rc, state);
    inner->DrawButton(canvas, rc, state);
  }
};

static void
DrawMapOverlayShadow(Canvas &canvas, Button &button) noexcept
{
  PixelRect neighbors[4];
  unsigned n_neighbors = 0;

  if (auto *main = dynamic_cast<MainWindow *>(button.GetParent()))
    n_neighbors = main->CollectOverlayShadowNeighbors(button, neighbors);

  ButtonFrameRenderer::DrawFaceShadow(canvas, button.GetClientRect(),
                                      {neighbors, n_neighbors});
}

static std::unique_ptr<ButtonRenderer>
MakeMapOverlaySymbolButton(const ButtonLook &look,
                           const char *caption) noexcept
{
  return std::make_unique<ShowMapOverlayButtonRenderer>(
    std::make_unique<SymbolButtonRenderer>(
      look, caption, SymbolButtonRenderer::Style::OVERLAY));
}

void
ShowMenuButton::Create(ContainerWindow &parent, const ButtonLook &look,
                       const PixelRect &rc, WindowStyle style) noexcept
{
  Button::Create(parent, rc, style, MakeMapOverlaySymbolButton(look, "h"));
  SetTransparent();
}

bool
ShowMenuButton::OnClicked() noexcept
{
  InputEvents::ShowMenu();
  return true;
}

void
ShowMenuButton::OnPaint(Canvas &canvas) noexcept
{
  DrawMapOverlayShadow(canvas, *this);
  Button::OnPaint(canvas);
}

void
ShowQuickMenuButton::Create(ContainerWindow &parent, const ButtonLook &look,
                            const PixelRect &rc,
                            WindowStyle style) noexcept
{
  Button::Create(parent, rc, style, MakeMapOverlaySymbolButton(look, "q"));
  SetTransparent();
}

bool
ShowQuickMenuButton::OnClicked() noexcept
{
  InputEvents::eventQuickMenu(nullptr);
  return true;
}

void
ShowQuickMenuButton::OnPaint(Canvas &canvas) noexcept
{
  DrawMapOverlayShadow(canvas, *this);
  Button::OnPaint(canvas);
}

void
ShowZoomButton::Create(ContainerWindow &parent, const ButtonLook &look,
                       const PixelRect &rc, Sign _sign,
                       WindowStyle style) noexcept
{
  sign = _sign;
  Button::Create(parent, rc, style,
                 MakeMapOverlaySymbolButton(look,
                                          sign == Sign::ZOOM_IN ? "+" : "-"));
  SetTransparent();
}

bool
ShowZoomButton::OnClicked() noexcept
{
  InputEvents::eventZoom(sign == Sign::ZOOM_IN ? "in" : "out");
  return true;
}

void
ShowZoomButton::OnPaint(Canvas &canvas) noexcept
{
  DrawMapOverlayShadow(canvas, *this);
  Button::OnPaint(canvas);
}

#ifdef ANDROID

void
ShowRotateButton::Create(ContainerWindow &parent, const ButtonLook &look,
                         const PixelRect &rc,
                         WindowStyle style) noexcept
{
  Button::Create(parent, rc, style, MakeMapOverlaySymbolButton(look, "r"));
  SetTransparent();
}

bool
ShowRotateButton::OnClicked() noexcept
{
  /* query the device sensor for the current physical orientation
     and rotate to it */
  if (native_view != nullptr) {
    auto orientation = static_cast<DisplayOrientation>(
      native_view->GetPhysicalOrientation(Java::GetEnv()));
    if (orientation != DisplayOrientation::DEFAULT)
      Display::Rotate(orientation);
  }

  /* hide the button immediately */
  Hide();

  return true;
}

#endif /* ANDROID */
