// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "InfoBoxArrange.hpp"
#include "InfoBoxArrangeWindow.hpp"
#include "InfoBoxLayout.hpp"
#include "InfoBoxManager.hpp"
#include "InfoBoxWindow.hpp"
#include "Asset.hpp"
#include "Form/Button.hpp"
#include "Form/ButtonPanel.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "Look/DialogLook.hpp"
#include "Look/Look.hpp"
#include "Screen/Layout.hpp"
#include "UIGlobals.hpp"
#include "UIState.hpp"
#include "ui/event/Timer.hpp"
#include "ui/window/ContainerWindow.hpp"
#include "ui/window/SingleWindow.hpp"

#ifdef ANDROID
#include "Android/SystemGesture.hpp"
#endif

#include <cstdlib>
#include <memory>

using namespace UI;

int
InfoBoxArrange::FindNeighbour(const PixelRect *positions, unsigned count,
                              PixelPoint origin, int dx, int dy) noexcept
{
  int best = -1, best_distance = 0;

  for (unsigned i = 0; i < count; ++i) {
    const PixelPoint p = positions[i].GetCenter();
    const int along = (p.x - origin.x) * dx + (p.y - origin.y) * dy;
    if (along <= 0)
      continue;

    /* the closest slot in that direction wins, and among those the
       one which is least off to the side */
    const int across = std::abs((p.x - origin.x) * dy
                                - (p.y - origin.y) * dx);
    const int distance = along + 4 * across;

    if (best < 0 || distance < best_distance) {
      best = i;
      best_distance = distance;
    }
  }

  return best;
}

namespace {

/** the InfoBox configuration as it was when the mode was entered */
InfoBoxSettings::Panel saved_panel;
unsigned saved_panel_index;

/**
 * Full-screen overlay: cards plus a real Help/Close #ButtonPanel.
 * Hidden (not destroyed) when the mode ends, because that happens
 * from its own event handler.  The inactivity timeout is the same as
 * the main menu.
 */
class OverlayWindow final : public ContainerWindow {
  class ArrangeWindow final : public InfoBoxArrangeWindow {
    OverlayWindow &overlay;

  public:
    explicit ArrangeWindow(OverlayWindow &_overlay) noexcept
      :InfoBoxArrangeWindow(UIGlobals::GetLook().info_box,
                            UIGlobals::GetDialogLook(),
                            Style::MAP),
       overlay(_overlay) {}

  protected:
    void OnArrangeActivity() noexcept override {
      overlay.RestartTimeout();
    }

    void OnArrangeSuspend() noexcept override {
      overlay.timeout_timer.Cancel();
    }

    bool OnArrangeCancel() noexcept override {
      InfoBoxArrange::Cancel();
      return true;
    }
  };

  ArrangeWindow arrange;
  ButtonPanel buttons;
  UI::Timer timeout_timer{[]{ InfoBoxArrange::Save(); }};

  /**
   * The cards, the description and Help/Close.  On Android they are
   * laid out below the swipe-down band.  The map keeps its own layout.
   */
  InfoBoxLayout::Layout page_layout;

  static void HideInfoBoxes() noexcept {
    for (unsigned i = 0; i < InfoBoxManager::layout.count; ++i)
      if (auto *window = InfoBoxManager::GetWindow(i))
        window->FastHide();
  }

  static void ShowInfoBoxes() noexcept {
    for (unsigned i = 0; i < InfoBoxManager::layout.count; ++i)
      if (auto *window = InfoBoxManager::GetWindow(i))
        window->Show();
  }

public:
  OverlayWindow() noexcept
    :arrange(*this),
     buttons(*this, UIGlobals::GetDialogLook().button) {}

  InfoBoxArrangeWindow &GetArrange() noexcept {
    return arrange;
  }

  void RestartTimeout() noexcept {
    timeout_timer.Schedule(CommonInterface::GetUISettings().menu_timeout);
  }

  void Create(SingleWindow &parent) noexcept {
    WindowStyle style;
    style.Hide();
    style.ControlParent();
    ContainerWindow::Create(parent, parent.ContainerWindow::GetClientRect(),
                            style);

    /* the map below must still be painted */
    SetTransparent();

    arrange.Create(*this, GetClientRect());
    buttons.Add(_("Help"), [this]{ arrange.ShowHelp(); });
    buttons.Add(_("Close"), []{ InfoBoxArrange::Save(); });
  }

  /**
   * Where the cards, the description and the buttons are laid out.
   * The overlay stays full screen.  The cards use the safe area, so
   * a stretched column is not on the glass: on Android a drag inward
   * from that edge is cancelled as a system gesture.  The top also
   * drops only the part of the swipe-down band that still covers
   * the safe area.
   */
  [[nodiscard]]
  static PixelRect GetContentRect() noexcept {
    const PixelRect page = UIGlobals::GetMainWindow().GetSafeAreaRect();
#ifdef ANDROID
    return Android::ContentRectBelowTopGesture(page);
#else
    return page;
#endif
  }

  void UpdateLayout() noexcept {
    if (!arrange.IsDefined())
      return;

    /* the overlay covers the whole window, including the areas outside
       the client rect (e.g. behind the iOS notch) */
    const PixelRect window = GetParent() != nullptr
      ? GetParent()->ContainerWindow::GetClientRect()
      : GetClientRect();
    const PixelRect full = GetParent() != nullptr
      ? GetParent()->GetClientRect()
      : GetClientRect();
    const PixelRect here = GetPosition();
    if (here.left != window.left || here.top != window.top ||
        here.right != window.right || here.bottom != window.bottom) {
      /* OnResize runs this again once the overlay covers the screen */
      Move(window);
      return;
    }

    arrange.Move(GetClientRect());

    const unsigned title_scale =
      CommonInterface::GetUISettings().info_boxes.scale_title_font;
    const PixelRect page = GetContentRect();
    page_layout =
      InfoBoxLayout::Calculate(page, InfoBoxManager::layout.geometry,
                               title_scale, full.GetSize());

    /* Help/Close sit in the hole between the cards; left vs bottom
       follows the screen, not the hole */
    const auto origin = GetPosition().GetTopLeft();
    PixelRect remaining = page_layout.remaining;
    remaining.Offset(-origin.x, -origin.y);

    const bool landscape = full.GetWidth() > full.GetHeight();
    PixelRect content = landscape
      ? buttons.LeftLayout(remaining)
      : buttons.BottomLayout(remaining);
    content.Offset(origin.x, origin.y);

    arrange.SetLayout(page_layout, content);
    /* the card window fills the page; keep Help/Close above it */
    buttons.Raise();
  }

  /** Show the overlay and hide the InfoBox windows behind it. */
  void Enter() noexcept {
    auto &parent = UIGlobals::GetMainWindow();
    if (!IsDefined())
      Create(parent);

    arrange.SetPanel(InfoBoxManager::GetPanel(saved_panel_index));
    UpdateLayout();
    /* Create() hides the cards, as the settings dialog does; that
       dialog shows them from Widget::Show(), which this overlay
       never has */
    arrange.Show();
    Show();
    BringToTop();

    HideInfoBoxes();
    /* after hiding the InfoBoxes, so that a hidden one cannot keep
       the keyboard focus */
    arrange.SetFocus();
    buttons.Raise();
  }

  void Leave() noexcept {
    arrange.Drop();
    Hide();
    FocusParent();
    timeout_timer.Cancel();

    ShowInfoBoxes();
    InfoBoxManager::Refresh();
    InfoBoxManager::ScheduleRedraw();
  }

protected:
  void OnPaint(Canvas &canvas) noexcept override {
    ContainerWindow::OnPaint(canvas);
    /* after the buttons, so the carried card covers Help/Close
       without hiding them when the dim comes forward */
    if (arrange.IsDefined() && arrange.IsVisible())
      arrange.PaintFloatingCard(canvas);
  }

  void OnResize(PixelSize new_size) noexcept override {
    ContainerWindow::OnResize(new_size);

    if (arrange.IsDefined())
      UpdateLayout();
  }
};

std::unique_ptr<OverlayWindow> overlay;

void
Enter() noexcept
{
  /* display mode can switch the current panel while the overlay is
     up; save and cancel must still talk to the panel we opened */
  saved_panel_index = CommonInterface::GetUIState().panel_index;
  saved_panel = InfoBoxManager::GetPanel(saved_panel_index);
  if (overlay == nullptr)
    overlay = std::make_unique<OverlayWindow>();
  overlay->Enter();
}

} // namespace

bool
InfoBoxArrange::IsActive() noexcept
{
  return overlay != nullptr && overlay->IsVisible();
}

void
InfoBoxArrange::Begin(unsigned id) noexcept
{
  if (InfoBoxManager::GetWindow(id) == nullptr)
    return;

  if (!IsActive())
    Enter();

  overlay->GetArrange().SelectSlot(id);
  overlay->RestartTimeout();
}

void
InfoBoxArrange::Begin() noexcept
{
  if (IsActive() || InfoBoxManager::GetWindow(0) == nullptr)
    return;

  Enter();
  overlay->GetArrange().FocusSlot(0);
  overlay->RestartTimeout();
}

bool
InfoBoxArrange::SetFocus() noexcept
{
  if (!IsActive())
    return false;

  overlay->GetArrange().SetFocus();
  return true;
}

void
InfoBoxArrange::Save() noexcept
{
  if (!IsActive())
    return;

  overlay->Leave();
  InfoBoxManager::SavePanel(saved_panel_index);
}

void
InfoBoxArrange::Cancel() noexcept
{
  if (!IsActive())
    return;

  InfoBoxManager::GetPanel(saved_panel_index) = saved_panel;
  overlay->Leave();
}

void
InfoBoxArrange::Reset() noexcept
{
  if (overlay != nullptr && InfoBoxArrangeWindow::IsModalDialogOpen()) {
    /* A modal dialog of the overlay (e.g. the InfoBox picker in
       ShowPicker()) runs a nested event loop, and a resize during
       that loop ends up here via InfoBoxManager::Destroy().  Then an
       arrange-window method is on the call stack, so freeing the
       overlay would be a use-after-free: only hide it, and let the
       next Reset() (once no modal is open) free it.  At shutdown,
       MainWindow::Deinitialise() runs while the event loop is over, so
       no modal can be open there and the overlay is freed normally. */
    overlay->Hide();
    /* Hide() does not clear the keyboard focus; move it to a visible
       window, so the hidden overlay does not keep receiving keys */
    overlay->FocusParent();
    return;
  }

  overlay.reset();
}

bool
InfoBoxArrange::PastTouchSlop(PixelPoint a, PixelPoint b) noexcept
{
  const int slop = Layout::Scale(HasTouchScreen() ? 20 : 10);
  return (a - b).MagnitudeSquared() >= slop * slop;
}
