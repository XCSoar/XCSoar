// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ArrowPagerWidget.hpp"
#include "ArrowPagerGesture.hpp"
#include "ButtonPanelWidget.hpp"
#include "QuickGuidePageWidget.hpp"
#include "VScrollWidget.hpp"
#include "WindowWidget.hpp"
#include "Form/ButtonPanel.hpp"
#include "Screen/Layout.hpp"
#include "ui/event/KeyCode.hpp"
#include "ui/window/ContainerWindow.hpp"
#include "Language/Language.hpp"
#include "Form/Form.hpp"
#include "Renderer/ButtonRenderer.hpp"
#include "Renderer/SymbolButtonRenderer.hpp"
#include "Renderer/TextButtonRenderer.hpp"

#include <algorithm>

ArrowPagerWidget::Layout::Layout(const ButtonLook &look, PixelRect rc,
                                 const Widget *extra_widget) noexcept
  :main(rc)
{
  const unsigned width = rc.GetWidth(), height = rc.GetHeight();
  const unsigned button_height = ::Layout::GetMaximumControlHeight();

  /* the buttons keep the gap to the dialog edges that they have
     between each other */
  const int margin = (int)ButtonFrameRenderer::GetEdgeMargin(rc);

  if (width > height) {
    /* landscape */

    /* Size for Close or Back so a caller can swap the caption without
       clipping. */
    const unsigned close_button_width =
      std::max(TextButtonRenderer::GetMinimumButtonWidth(look, _("Close")),
               TextButtonRenderer::GetMinimumButtonWidth(look, _("Back")));
    const unsigned arrow_buttons_width =
      2 * ::Layout::GetMaximumControlHeight();

    unsigned left_column_width = std::max(close_button_width,
                                          arrow_buttons_width);
    if (extra_widget != nullptr) {
      const auto max_size = extra_widget->GetMaximumSize();
      if (max_size.width > left_column_width)
        left_column_width = max_size.width;
    }

    auto left_column_rect = main.CutLeftSafe(left_column_width + 2 * margin);
    left_column_rect.Grow(-margin);

    /* close button on the bottom left */

    close_button = left_column_rect.CutBottomSafe(button_height);

    /* previous/next buttons above the close button */

    auto previous_next_buttons = left_column_rect.CutBottomSafe(button_height);

    std::tie(previous_button, next_button) = previous_next_buttons.VerticalSplit();

    /* the remaining area is "extra" */

    extra = left_column_rect;
  } else {
    /* portrait */

    auto bottom_row_rect = main.CutBottomSafe(button_height + 2 * margin);
    bottom_row_rect.Grow(-margin);

    /* buttons distributed on the bottom line */

    const auto [a, b] = bottom_row_rect.VerticalSplit();

    std::tie(previous_button, next_button) = a.VerticalSplit();
    close_button = b;

    /* "extra" gets another row, as long as it asks for room */

    if (extra_widget != nullptr &&
        extra_widget->GetMinimumSize().height > 0) {
      extra = main.BottomAligned(button_height);
      main = rc.RemainingAboveSafe(extra);
    } else
      /* an empty rectangle, so that the widget is still placed
         somewhere */
      extra = main.BottomAligned(0);
  }
}

PixelSize
ArrowPagerWidget::GetMinimumSize() const noexcept
{
  PixelSize result = PagerWidget::GetMinimumSize();
  result.width += ::Layout::Scale(50u);
  result.height += 2 * ::Layout::GetMinimumControlHeight();
  return result;
}

PixelSize
ArrowPagerWidget::GetMaximumSize() const noexcept
{
  PixelSize result = PagerWidget::GetMinimumSize();
  result.width += ::Layout::Scale(80u);
  result.height += 2 * ::Layout::GetMaximumControlHeight();
  return result;
}

void
ArrowPagerWidget::Initialise(ContainerWindow &parent,
                             const PixelRect &rc) noexcept
{
  PagerWidget::Initialise(parent, rc);

  if (extra != nullptr)
    extra->Initialise(parent, rc);
}

void
ArrowPagerWidget::Prepare(ContainerWindow &parent,
                          const PixelRect &rc) noexcept
{
  const Layout layout(look, rc, extra.get());
  PagerWidget::Prepare(parent, layout.main);

  if (extra != nullptr)
    extra->Prepare(parent, layout.extra);

  WindowStyle style;
  style.Hide();
  style.TabStop();

  previous_button.Create(parent, layout.previous_button, style,
                         std::make_unique<SymbolButtonRenderer>(look, "<"),
                         [this](){ Previous(false); });
  next_button.Create(parent, layout.next_button, style,
                     std::make_unique<SymbolButtonRenderer>(look, ">"),
                     [this](){
                       if (HasNextPage() && CanAdvance())
                         Next(false);
                     });
  close_button.Create(parent, look,
                      pending_close_caption ? pending_close_caption
                                            : _("Close"),
                      layout.close_button,
                      style, close_callback);
  pending_close_caption = nullptr;

  WireHorizontalSwipeToPages();
}

void
ArrowPagerWidget::WireHorizontalSwipeToPages() noexcept
{
  if (GetSize() < 2)
    return;

  const auto swipe = MakeArrowPagerSwipeCallback(this);

  for (unsigned i = 0; i < GetSize(); ++i) {
    Widget &w = GetWidget(i);
    if (auto *vs = dynamic_cast<VScrollWidget *>(&w))
      vs->SetGestureCallback(swipe);
    else if (auto *pg = dynamic_cast<QuickGuidePageWidget *>(&w))
      pg->SetGestureCallback(swipe);
  }
}

void
ArrowPagerWidget::Show(const PixelRect &rc) noexcept
{
  const Layout layout(look, rc, extra.get());
  PagerWidget::Show(layout.main);

  previous_button.MoveAndShow(layout.previous_button);
  next_button.MoveAndShow(layout.next_button);
  close_button.MoveAndShow(layout.close_button);

  if (extra != nullptr)
    extra->Show(layout.extra);

  UpdateButtons();
}

void
ArrowPagerWidget::Hide() noexcept
{
  PagerWidget::Hide();

  previous_button.Hide();
  next_button.Hide();
  close_button.Hide();

  if (extra != nullptr)
    extra->Hide();
}

void
ArrowPagerWidget::Move(const PixelRect &rc) noexcept
{
  const Layout layout(look, rc, extra.get());
  PagerWidget::Move(layout.main);

  previous_button.Move(layout.previous_button);
  next_button.Move(layout.next_button);
  close_button.Move(layout.close_button);

  if (extra != nullptr)
    extra->Move(layout.extra);
}

bool
ArrowPagerWidget::SetFocus() noexcept
{
  if (!PagerWidget::SetFocus())
    close_button.SetFocus();

  return true;
}

bool
ArrowPagerWidget::HasFocus() const noexcept
{
  return PagerWidget::HasFocus() ||
    previous_button.HasFocus() ||
    next_button.HasFocus() ||
    close_button.HasFocus() ||
    (extra != nullptr && extra->HasFocus());
}

bool
ArrowPagerWidget::FocusPageBottom() noexcept
{
  Widget &page = GetCurrentWidget();
  if (auto *qg = dynamic_cast<QuickGuidePageWidget *>(&page)) {
    if (qg->FocusBottomBar(true))
      return true;
    return page.SetFocus();
  }

  /* Prefer the last TabStop so Up from chrome reverses Down leaving
     a RowForm (SetFocus alone would hit the first control). */
  Widget *inner = &page;
  if (auto *vs = dynamic_cast<VScrollWidget *>(&page))
    inner = &vs->GetWidget();

  if (auto *ww = dynamic_cast<WindowWidget *>(inner)) {
    auto *cw = dynamic_cast<ContainerWindow *>(&ww->GetWindow());
    if (cw != nullptr && cw->FocusLastControl())
      return true;
  }

  if (!page.SetFocus())
    return false;

  /* Reserved-scrollbar rich text: highlight the last visible item.
     SetFocus alone leaves the scroller focused with nothing
     selected (same as #QuickGuidePageWidget wrapping Up from the
     bottom bar).  Call the inner widget so the scroller does not
     treat this as a page-scroll. */
  if (auto *vs = dynamic_cast<VScrollWidget *>(&page))
    if (vs->ReservesScrollbar())
      vs->GetWidget().KeyPress(KEY_UP);

  return true;
}

bool
ArrowPagerWidget::FocusPageStart() noexcept
{
  Widget &page = GetCurrentWidget();
  if (!page.SetFocus())
    return false;

  /* Highlight the first visible link/checkbox.  A page with no
     items just keeps window focus. */
  Widget *inner = &page;
  if (auto *vs = dynamic_cast<VScrollWidget *>(&page))
    inner = &vs->GetWidget();
  inner->KeyPress(KEY_DOWN);
  return true;
}

bool
ArrowPagerWidget::MoveChromeFocusUp() noexcept
{
  /* Portrait chrome order: prev | next | Close.  Up walks toward the
     page: Close → next → prev → page bottom. */
  if (close_button.HasFocus()) {
    if (next_button.IsEnabled()) {
      next_button.SetFocus();
      return true;
    }
    if (previous_button.IsEnabled()) {
      previous_button.SetFocus();
      return true;
    }
    return FocusPageBottom();
  }

  if (next_button.HasFocus()) {
    if (previous_button.IsEnabled()) {
      previous_button.SetFocus();
      return true;
    }
    return FocusPageBottom();
  }

  if (previous_button.HasFocus())
    return FocusPageBottom();

  return false;
}

bool
ArrowPagerWidget::FocusChromeStart() noexcept
{
  if (previous_button.IsEnabled())
    previous_button.SetFocus();
  else if (next_button.IsEnabled())
    next_button.SetFocus();
  else
    close_button.SetFocus();
  return true;
}

bool
ArrowPagerWidget::PageHandsOffToChrome(bool key_up) const noexcept
{
  const Widget &page = GetCurrentWidget();
  if (auto *qg = dynamic_cast<const QuickGuidePageWidget *>(&page))
    /* Down: only from the bottom bar (content goes there first).
       Up: from content at the top (bottom bar handles Up itself). */
    return key_up || qg->IsBottomBarFocused();

  if (auto *bp = dynamic_cast<const ButtonPanelWidget *>(&page))
    /* Down leads from the content to the buttons of the page, and
       only from there to the pager. */
    return !key_up && bp->GetButtonPanel().HasFocus();

  /* Credits / Checklist: reserved-scrollbar rich text. */
  if (auto *vs = dynamic_cast<const VScrollWidget *>(&page))
    return vs->ReservesScrollbar();

  return false;
}

bool
ArrowPagerWidget::MoveChromeFocusDown() noexcept
{
  if (close_button.HasFocus()) {
    /* Wrap back into reserved-scrollbar rich text (Checklist,
       Credits).  Other pages stay on Close. */
    if (PageHandsOffToChrome(false))
      return FocusPageStart();
    return true;
  }

  if (previous_button.HasFocus()) {
    if (next_button.IsEnabled())
      next_button.SetFocus();
    else
      close_button.SetFocus();
    return true;
  }

  if (next_button.HasFocus()) {
    close_button.SetFocus();
    return true;
  }

  return PageHandsOffToChrome(false) && FocusChromeStart();
}

bool
ArrowPagerWidget::KeyPress(unsigned key_code) noexcept
{
  const bool chrome_focused =
    previous_button.HasFocus() ||
    next_button.HasFocus() ||
    close_button.HasFocus();

  /* When chrome has focus, do not forward to the page.  Unfocused
     rich text would treat Down as "no current item -> first link"
     without taking focus, so Close stayed highlighted and Enter
     activated that first item. */
  if (!chrome_focused && PagerWidget::KeyPress(key_code))
    return true;

  if (extra != nullptr && extra->KeyPress(key_code))
    return true;

  switch (key_code) {
  case KEY_UP:
    if (MoveChromeFocusUp())
      return true;
    /* Content at top declined Up; rich-text OnKeyCheck would
       otherwise swallow further Ups. */
    if (PageHandsOffToChrome(true)) {
      close_button.SetFocus();
      return true;
    }
    return false;

  case KEY_DOWN:
    return MoveChromeFocusDown();

  case KEY_LEFT:
    if (Previous(true))
      SetFocus();
    return true;

  case KEY_RIGHT:
    if (CanAdvance() && Next(true))
      SetFocus();
    return true;

  default:
    return false;
  }
}

void
ArrowPagerWidget::OnPageFlipped() noexcept
{
  PagerWidget::OnPageFlipped();
  UpdateButtons();
}

void
ArrowPagerWidget::UpdateNextButtonState() noexcept
{
  if (next_button.IsDefined())
    next_button.SetEnabled(HasNextPage() && CanAdvance());
}

void
ArrowPagerWidget::UpdateButtons() noexcept
{
  const bool enable = GetSize() >= 2;
  const bool previous = enable && GetCurrentIndex() > 0;
  previous_button.SetEnabled(previous);
  next_button.SetEnabled(enable && HasNextPage() && CanAdvance());

  /* Arriving on the first page by the previous button leaves focus
     on a control that is now disabled. */
  if (!previous && previous_button.HasFocus()) {
    if (next_button.IsEnabled())
      next_button.SetFocus();
    else
      close_button.SetFocus();
  }
}
