// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Asset.hpp"
#include "Dialogs/Dialogs.h"
#include "Hardware/CPU.hpp"
#include "Form/Button.hpp"
#include "Form/GridView.hpp"
#include "InfoBoxes/InfoBoxArrange.hpp"
#include "Input/InputEvents.hpp"
#include "Language/Language.hpp"
#include "Look/DialogLook.hpp"
#include "Look/InfoBoxLook.hpp"
#include "Look/Look.hpp"
#include "Math/Util.hpp"
#include "Menu/ButtonLabel.hpp"
#include "Menu/MenuData.hpp"
#include "Profile/Profile.hpp"
#include "Renderer/ButtonRenderer.hpp"
#include "Renderer/SymbolButtonRenderer.hpp"
#include "Renderer/TextRenderer.hpp"
#include "Screen/Layout.hpp"
#include "UIGlobals.hpp"
#include "Widget/WindowWidget.hpp"
#include "WidgetDialog.hpp"
#include "ui/canvas/Canvas.hpp"
#ifdef ENABLE_OPENGL
#include "ui/canvas/opengl/Scissor.hpp"
#endif
#include "ui/event/KeyCode.hpp"
#include "ui/event/PeriodicTimer.hpp"
#include "ui/event/Timer.hpp"
#include "util/StaticString.hxx"

#include <algorithm>
#include <string>

#include <boost/container/static_vector.hpp>
#include <memory>

class QuickMenuButtonRenderer final : public ButtonRenderer {
  const DialogLook &look;

  TextRenderer text_renderer;

  StaticString<100> caption;

public:
  explicit QuickMenuButtonRenderer(const DialogLook &_look,
                                   const char *_caption) noexcept
    :look(_look), caption(_caption) {
    text_renderer.SetCenter();
    text_renderer.SetVCenter();
    text_renderer.SetControl();
  }

  void SetCaption(const char *text) noexcept {
    caption = text;
  }

  [[gnu::pure]]
  unsigned GetMinimumButtonWidth() const noexcept override;

  void DrawButton(Canvas &canvas, const PixelRect &rc,
                  ButtonState state) const noexcept override;

  /** Rounded card.  The grid paints this under the finger. */
  void DrawFace(Canvas &canvas, const PixelRect &rc, ButtonState state,
                unsigned hold_fade, bool keyboard_highlight) const noexcept;

  /** @param hold_fade 0…256, the arrange long-press fill */
  void Paint(Canvas &canvas, const PixelRect &rc, ButtonState state,
             unsigned hold_fade, bool keyboard_highlight) const noexcept;
};

unsigned
QuickMenuButtonRenderer::GetMinimumButtonWidth() const noexcept
{
  return 2 * Layout::GetTextPadding()
    + look.heading1_font.TextSize(caption).width;
}

void
QuickMenuButtonRenderer::DrawButton(Canvas &canvas, const PixelRect &rc,
                                    ButtonState state) const noexcept
{
  Paint(canvas, rc, state, 0, false);
}

void
QuickMenuButtonRenderer::DrawFace(Canvas &canvas, const PixelRect &rc,
                                  ButtonState state, unsigned hold_fade,
                                  bool keyboard_highlight) const noexcept
{
  const InfoBoxLook &cards = UIGlobals::GetLook().info_box;

  PixelRect card = rc;
  card.Grow(-(int)cards.preview_padding);
  if (card.GetWidth() <= 0 || card.GetHeight() <= 0)
    card = rc;

  const bool pressed = state == ButtonState::PRESSED;
  /* Rearrange keeps the halo.  Normal mode fills the card with the
     same highlight as a focused dialog button. */
  const bool highlighted = keyboard_highlight && !pressed;
  const Color fill = pressed
    ? cards.preview_active_color
    : highlighted
    ? look.button.focused.background_color
    : cards.background_color;

  InfoBoxArrange::DrawArrangeCard(canvas, cards, card, fill,
                                  !pressed && !highlighted &&
                                  state == ButtonState::FOCUSED,
                                  hold_fade,
                                  pressed ? cards.preview_active_color
                                          : fill);

  Color text = cards.title.fg_color;
  if (pressed)
    text = HasColors() ? COLOR_WHITE : cards.background_color;
  else if (highlighted)
    text = look.button.focused.foreground_color;
  else if (state == ButtonState::DISABLED)
    text = look.button.disabled.color;

  canvas.SetBackgroundTransparent();
  canvas.SetTextColor(text);
  canvas.Select(look.heading1_font);
  text_renderer.Draw(canvas, card, caption);
}

void
QuickMenuButtonRenderer::Paint(Canvas &canvas, const PixelRect &rc,
                               ButtonState state, unsigned hold_fade,
                               bool keyboard_highlight) const noexcept
{
  /* The slot matches the dialog.  The card that follows the finger
     is only the rounded face, painted by the grid. */
  canvas.Select(look.background_brush);
  canvas.DrawRectangle(rc);
  DrawFace(canvas, rc, state, hold_fade, keyboard_highlight);
}

class QuickMenu;

class QuickMenuGrid;

/**
 * A Quick Menu card.  A short tap runs the command.  Hold until the
 * card fills, then lift, to enter rearrange.  In that mode a drag
 * exchanges cards, as in InfoBox arrange.  The window stays in its
 * slot; the grid paints the card that follows the finger.
 */
class QuickMenuButton final : public Button {
  QuickMenu &owner;
  unsigned index;

public:
  QuickMenuButton(QuickMenu &owner, unsigned index,
                  ContainerWindow &parent, const PixelRect &rc,
                  WindowStyle style,
                  std::unique_ptr<ButtonRenderer> renderer) noexcept;

protected:
  bool OnKeyCheck(unsigned key_code) const noexcept override;
  bool OnKeyDown(unsigned key_code) noexcept override;
  bool OnKeyUp(unsigned key_code) noexcept override;
  bool OnMouseDown(PixelPoint p) noexcept override;
  bool OnMouseMove(PixelPoint p, unsigned keys) noexcept override;
  bool OnMouseUp(PixelPoint p) noexcept override;
  void OnCancelMode() noexcept override;
  void OnSetFocus() noexcept override;
  void OnKillFocus() noexcept override;
  void OnPaint(Canvas &canvas) noexcept override;
};

class QuickMenu final : public WindowWidget {
  friend class QuickMenuGrid;
  friend class QuickMenuFrame;
  struct Slot {
    unsigned menu_index = 0;
    unsigned event = 0;
    bool enabled = false;
    StaticString<100> caption;
  };

  WndForm &dialog;
  Menu &menu;

  boost::container::static_vector<QuickMenuButton,
                                GridView::MAX_ITEMS> buttons;

  Slot slots[GridView::MAX_ITEMS];
  Slot slot_snapshot[GridView::MAX_ITEMS];
  MenuItem menu_snapshot[Menu::MAX_ITEMS];
  /** Order when arranging started.  Cancel restores it. */
  Slot session_slots[GridView::MAX_ITEMS];
  MenuItem session_menu[Menu::MAX_ITEMS];
  unsigned n_slots = 0;
  /** An exchange in this arrange session is not in the profile yet. */
  bool order_dirty = false;

  /** The card under the finger, or −1.  Follows the item as it swaps. */
  int press_index = -1;

  /** Slot rect when the card left its home.  A page turn moves the
      hidden button, so the painted card cannot read it back. */
  PixelRect card_anchor;
  PixelPoint drag_at;
  /** The grid is painting the grabbed card.  The slot stays empty. */
  bool card_floating = false;
  /** Set when the finger returns to the grid, so one edge
      crossing turns a single page. */
  bool page_turn_ready = true;

  /** Last menu button with keyboard focus, or −1.  The arrange halo
      stays here so the cursor is visible when focus is on Close. */
  int selected = -1;
  PixelPoint press_origin;
  bool press_moved = false;
  bool have_snapshot = false;

  /** SetEnabled() cancels a drag.  Ignore that while painting a slot. */
  bool updating_slot = false;

  /** Keyboard carry, or −1.  Only while #rearranging. */
  int carried = -1;
  /** Enter is down.  A repeat must not take or drop after focus moves. */
  bool return_down = false;
  /** Card that received this Enter press, or −1. */
  int return_index = -1;
  int hold_index = -1;
  bool hold_armed = false;

  /** Hold-to-fill has been lifted.  Drags exchange cards. */
  bool rearranging = false;

  unsigned row_height = 0;
  unsigned titlebar_height = 0;
  unsigned column_width = 0;

  /** Arrows on the left.  Save and Cancel while arranging, Close
      otherwise.  This dialog lays them out; the shared panel is empty. */
  std::unique_ptr<Button> previous_button;
  std::unique_ptr<Button> next_button;
  std::unique_ptr<Button> save_button;
  std::unique_ptr<Button> cancel_button;
  std::unique_ptr<Button> close_button;

  static constexpr unsigned MIN_COLUMNS = 3;
  static constexpr unsigned DESIRED_COLUMNS = 3;
  static const unsigned DESIRED_COLUMN_WIDTH;

  void CalculateColumnWidth(unsigned available_width) noexcept;

  void ShowSlot(unsigned i) noexcept;
  void ApplyGrid(const PixelRect &rc, bool show) noexcept;
  void LayoutFrame() noexcept;
  void LayoutBar(const PixelRect &rc) noexcept;
  void Snapshot() noexcept;
  void RestoreSnapshot() noexcept;
  int FindSlot(PixelPoint p) const noexcept;
  void FollowPointer(PixelPoint p) noexcept;
  void ReleaseDrag() noexcept;
  void MaybeTurnPage(PixelPoint p) noexcept;
  void ShowDragPage(unsigned page) noexcept;
  void Exchange(unsigned a, unsigned b) noexcept;

public:
  unsigned clicked_event;

  /** Arms the hold.  Lift after #InfoBoxArrange::LONG_PRESS enters
      rearrange instead of running the command. */
  UI::Timer hold_timer{[this]{ OnKeyHoldArmed(); }};

  /** Redraws the arrange hold glow. */
  UI::PeriodicTimer fade_timer{[this]{ OnHoldFade(); }};

  std::chrono::steady_clock::time_point hold_start{};

  QuickMenu(WndForm &_dialog, Menu &_menu) noexcept
    :dialog(_dialog), menu(_menu) {}

  void Activate(unsigned index) noexcept;
  /** @return false when the card does not take the finger */
  bool BeginPointer(unsigned index, PixelPoint p) noexcept;
  void MovePointer(PixelPoint p) noexcept;
  /** @return true when the command must not run */
  bool EndPointer(bool inside) noexcept;
  /** Lift.  #inside is the slot rect before the drag is released. */
  void FinishPointer(PixelPoint p) noexcept;
  void CancelPointer() noexcept;
  /** The grabbed card, in grid coordinates.  Nothing when it is still. */
  void PaintDraggedCard(Canvas &canvas) noexcept;

  [[gnu::pure]]
  bool IsRearranging() const noexcept {
    return rearranging;
  }

  [[gnu::pure]]
  bool IsCarried(unsigned index) const noexcept {
    return carried == (int)index;
  }

  /** The grabbed card is being painted away from its slot. */
  [[gnu::pure]]
  bool IsCardFloating() const noexcept {
    return card_floating;
  }

  /** This card is under the finger or carried with the cursor keys. */
  [[gnu::pure]]
  bool IsTaken(unsigned index) const noexcept {
    return press_index == (int)index || carried == (int)index;
  }

  /** 0…256 while this card is held still, otherwise zero. */
  unsigned HoldFade(unsigned index) const noexcept;

  [[gnu::pure]]
  bool IsSelected(unsigned index) const noexcept {
    return selected == (int)index;
  }

  void Select(unsigned index) noexcept;
  void FocusSelection() noexcept;

  void EnterRearrange(unsigned index) noexcept;
  /** Back to normal taps.  Does not write the profile. */
  void LeaveRearrange() noexcept;
  /** Keep this arrange session and return to normal taps. */
  void SaveRearrange() noexcept;
  /** Restore the order from when arranging started. */
  void CancelRearrange() noexcept;
  /** Write the profile if this session changed the order. */
  void CommitOrder() noexcept;
  void Take(unsigned index) noexcept;

  void NoteReturn(int index) noexcept {
    return_down = true;
    return_index = index;
  }

  void ClearReturn() noexcept {
    return_down = false;
    return_index = -1;
  }

  [[gnu::pure]]
  bool IsReturnDown() const noexcept {
    return return_down;
  }

  [[gnu::pure]]
  bool ReturnOwns(unsigned index) const noexcept {
    return return_down && return_index == (int)index;
  }

  /** ShowSlot() is applying a swap.  Its SetEnabled(false) must not
      drop the Enter latch. */
  [[gnu::pure]]
  bool IsUpdatingSlot() const noexcept {
    return updating_slot;
  }

  void BeginKeyHold(unsigned index) noexcept;
  /** Drop a hold whose card lost focus before the key came up. */
  void CancelKeyHold(unsigned index) noexcept;
  /** @return true when the hold carried the card */
  bool FinishKeyHold(unsigned index) noexcept;
  void OnKeyHoldArmed() noexcept;
  void StartHoldFade() noexcept;
  void StopHoldFade() noexcept;
  void OnHoldFade() noexcept;
  void DropCarry() noexcept;
  /** Move a carried card.  True when a card is carried, even if it
      cannot move that way. */
  bool MoveCarried(unsigned key_code) noexcept;

  QuickMenuGrid &GetGrid() noexcept;

  void NavigatePage(GridView::Direction direction) noexcept;
  void UpdateCaption() noexcept;
  void ReleaseGridCapture() noexcept;
  bool OnBarKey(unsigned key_code) noexcept;
  bool DownLeavesPage() noexcept;
  bool FocusAction() noexcept;

  bool Focus() noexcept {
    return SetFocus();
  }

  bool IsWindowReady() const noexcept {
    return IsDefined();
  }

protected:
  /* virtual methods from class Widget */
  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;
  void Show(const PixelRect &rc) noexcept override;
  void Move(const PixelRect &rc) noexcept override;
  bool SetFocus() noexcept override;
  bool KeyPress(unsigned key_code) noexcept override;
};

/**
 * The menu grid.  Capture stays here so a page turn can hide the
 * grabbed button without dropping the finger.  The card is painted
 * after the slots, so it is clipped to this window.
 */
class QuickMenuGrid final : public GridView {
  QuickMenu &owner;

public:
  explicit QuickMenuGrid(QuickMenu &_owner) noexcept
    :owner(_owner) {}

protected:
  bool OnMouseMove(PixelPoint p, unsigned keys) noexcept override;
  bool OnMouseUp(PixelPoint p) noexcept override;
  void OnCancelMode() noexcept override;
  void OnPaint(Canvas &canvas) noexcept override;
};

/**
 * Grid plus the arrow / Save / Cancel / Close row.  The dialog's
 * button panel stays empty.
 */
class QuickMenuFrame final : public PanelControl {
  QuickMenu &menu;
  QuickMenuGrid grid;

public:
  explicit QuickMenuFrame(QuickMenu &_menu) noexcept
    :menu(_menu), grid(_menu) {}

  QuickMenuGrid &GetGrid() noexcept {
    return grid;
  }

  void Create(ContainerWindow &parent, const PixelRect &rc,
              const WindowStyle style, unsigned column_width,
              unsigned row_height) noexcept {
    PanelControl::Create(parent, rc, style);
    WindowStyle grid_style;
    grid_style.ControlParent();
    grid.Create(*this, rc, grid_style, column_width, row_height);
  }

protected:
  void OnResize(PixelSize new_size) noexcept override;
};

/**
 * A bar button.  Enter's key-up clears the menu's held-Enter latch
 * when focus has left the card that received the press.
 */
class QuickMenuActionButton final : public Button {
  QuickMenu &owner;

public:
  QuickMenuActionButton(QuickMenu &_owner, ContainerWindow &parent,
                        const PixelRect &rc, WindowStyle style,
                        std::unique_ptr<ButtonRenderer> renderer,
                        Callback callback) noexcept
    :Button(parent, rc, style, std::move(renderer), std::move(callback)),
     owner(_owner) {}

  QuickMenuActionButton(QuickMenu &_owner, ContainerWindow &parent,
                        const ButtonLook &look, const char *caption,
                        const PixelRect &rc, WindowStyle style,
                        Callback callback) noexcept
    :Button(parent, look, caption, rc, style, std::move(callback)),
     owner(_owner) {}

protected:
  bool OnKeyUp(unsigned key_code) noexcept override {
    if (key_code == KEY_RETURN)
      owner.ClearReturn();
    return Button::OnKeyUp(key_code);
  }
};

/**
 * Put the defined RemoteStick entries into the order stored in the
 * profile.  Entries the profile does not mention stay at the end, in
 * their file order.
 */
static void
ApplyQuickMenuOrder(Menu &menu) noexcept
{
  menu.ApplyOrder(Profile::Get(ProfileKeys::QuickMenuOrder));
}

static void
SaveQuickMenuOrder(const Menu &menu) noexcept
{
  std::string order;
  for (unsigned i = 0; i < Menu::MAX_ITEMS; ++i) {
    if (!menu[i].IsDefined())
      continue;
    if (!order.empty())
      order.push_back(',');
    order.append(std::to_string(menu[i].event));
  }
  Profile::Set(ProfileKeys::QuickMenuOrder, order);
}

QuickMenuButton::QuickMenuButton(QuickMenu &_owner, unsigned _index,
                                 ContainerWindow &parent,
                                 const PixelRect &rc, WindowStyle style,
                                 std::unique_ptr<ButtonRenderer> renderer) noexcept
  :Button(parent, rc, style, std::move(renderer), {}),
   owner(_owner), index(_index)
{
  SetCallback([this]{ owner.Activate(index); });
}

bool
QuickMenuButton::OnKeyCheck(unsigned key_code) const noexcept
{
  if (owner.IsCarried(index) &&
      (key_code == KEY_LEFT || key_code == KEY_RIGHT ||
       key_code == KEY_UP || key_code == KEY_DOWN ||
       key_code == KEY_RETURN))
    return true;

  return Button::OnKeyCheck(key_code);
}

bool
QuickMenuButton::OnKeyDown(unsigned key_code) noexcept
{
  if (key_code == KEY_RETURN) {
    /* A key repeat is another KEY_DOWN.  Focus may already have
       moved, so the latch lives on the menu, not on this button. */
    if (owner.IsReturnDown())
      return true;

    owner.NoteReturn(index);
    if (owner.IsRearranging()) {
      if (owner.IsCarried(index))
        owner.DropCarry();
      else
        owner.Take(index);
    } else
      owner.BeginKeyHold(index);
    return true;
  }

  if (owner.MoveCarried(key_code))
    return true;

  return Button::OnKeyDown(key_code);
}

bool
QuickMenuButton::OnKeyUp(unsigned key_code) noexcept
{
  if (key_code != KEY_RETURN || !owner.IsReturnDown())
    return Button::OnKeyUp(key_code);

  const bool mine = owner.ReturnOwns(index);
  owner.ClearReturn();
  if (!mine || owner.IsRearranging())
    return true;

  if (!owner.FinishKeyHold(index) && IsEnabled())
    Click();
  return true;
}

bool
QuickMenuButton::OnMouseDown(PixelPoint p) noexcept
{
  if (!IsEnabled())
    return true;

  if (IsTabStop())
    SetFocus();

  /* Capture sits on the grid.  Hiding this button on a page turn
     must not drop the finger. */
  if (!owner.BeginPointer(index, ToParentCoordinates(p)))
    return true;

  if (ContainerWindow *parent = GetParent())
    parent->SetCapture();
  return true;
}

bool
QuickMenuButton::OnMouseMove([[maybe_unused]] PixelPoint p,
                             [[maybe_unused]] unsigned keys) noexcept
{
  /* The grid owns the drag, so this button does not see it. */
  return true;
}

bool
QuickMenuButton::OnMouseUp([[maybe_unused]] PixelPoint p) noexcept
{
  /* Mouse-up is delivered to the grid, which holds the capture. */
  return true;
}

void
QuickMenuButton::OnCancelMode() noexcept
{
  /* A swap disables the button that was left behind.  That cancel
     is not the user letting go of Enter. */
  if (!owner.IsUpdatingSlot() && owner.ReturnOwns(index))
    owner.ClearReturn();
  ReleaseCapture();
  owner.CancelPointer();
  Button::OnCancelMode();
}

void
QuickMenuButton::OnSetFocus() noexcept
{
  Button::OnSetFocus();
  owner.Select(index);
}

void
QuickMenuButton::OnKillFocus() noexcept
{
  /* Enter may still be down.  Leave the latch set so the next
     repeat does not take or drop the newly focused card. */
  owner.CancelKeyHold(index);
  Button::OnKillFocus();
}

void
QuickMenuButton::OnPaint(Canvas &canvas) noexcept
{
  /* The grabbed slot stays empty.  The grid paints the card. */
  const bool floating = owner.IsCardFloating();
  const bool taken = owner.IsTaken(index);
  if (floating && taken)
    return;

  /* Normal mode fills the keyboard cursor like a focused button.
     Rearrange keeps the halo, and a taken card uses the active fill.
     A drag must not leave that halo on the slot it started from. */
  const bool cursor = !floating &&
    (HasFocus() || owner.IsSelected(index));
  ButtonState state = ButtonState::ENABLED;
  if (taken)
    state = ButtonState::PRESSED;
  else if (cursor)
    state = ButtonState::FOCUSED;
  else if (!IsEnabled())
    state = ButtonState::DISABLED;

  static_cast<QuickMenuButtonRenderer &>(GetRenderer())
    .Paint(canvas, GetClientRect(), state, owner.HoldFade(index),
           cursor && !taken && !owner.IsRearranging());
}

void
QuickMenu::Prepare(ContainerWindow &parent, [[maybe_unused]] const PixelRect &rc) noexcept
{
  WindowStyle frame_style;
  frame_style.ControlParent();
  frame_style.Hide();

  const auto &dialog_look = UIGlobals::GetDialogLook();
  const auto &font = dialog_look.heading1_font;
  /* Gap around the hairline, same as an arrange card.  The painted
     face stays at least the in-flight control height. */
  const unsigned card_gap =
    UIGlobals::GetLook().info_box.preview_padding;

  titlebar_height = dialog_look.caption.font->GetHeight();

  PixelRect client_rc = dialog.GetClientAreaWindow().GetClientRect();
  const unsigned original_height = client_rc.GetHeight();
  if (original_height > titlebar_height) {
    client_rc.bottom = client_rc.top + (original_height - titlebar_height);
  }

  CalculateColumnWidth(client_rc.GetWidth());

  const unsigned face_height = std::max({
    2 * (Layout::GetTextPadding() + font.GetHeight()),
    Layout::GetMinimumControlHeight(),
    Layout::GetInflightButtonHeight(),
  });
  row_height = face_height + 2 * card_gap;

  auto frame = std::make_unique<QuickMenuFrame>(*this);
  QuickMenuFrame *frame_ptr = frame.get();
  SetWindow(std::move(frame));
  frame_ptr->Create(parent, client_rc, frame_style,
                    column_width, row_height);
  auto &grid_view = frame_ptr->GetGrid();

  WindowStyle button_style;
  button_style.TabStop();
  const PixelRect stub{0, 0, 1, 1};
  const auto &button_look = dialog_look.button;

  previous_button = std::make_unique<QuickMenuActionButton>(
    *this, *frame_ptr, stub, button_style,
    std::make_unique<SymbolButtonRenderer>(button_look, "<"),
    [this]() { NavigatePage(GridView::Direction::LEFT); });
  next_button = std::make_unique<QuickMenuActionButton>(
    *this, *frame_ptr, stub, button_style,
    std::make_unique<SymbolButtonRenderer>(button_look, ">"),
    [this]() { NavigatePage(GridView::Direction::RIGHT); });
  save_button = std::make_unique<QuickMenuActionButton>(
    *this, *frame_ptr, button_look, _("Save"), stub, button_style,
    [this]() { SaveRearrange(); });
  cancel_button = std::make_unique<QuickMenuActionButton>(
    *this, *frame_ptr, button_look, _("Cancel"), stub, button_style,
    [this]() { CancelRearrange(); });
  close_button = std::make_unique<QuickMenuActionButton>(
    *this, *frame_ptr, button_look, _("Close"), stub, button_style,
    [this]() { dialog.SetModalResult(mrCancel); });
  save_button->Hide();
  cancel_button->Hide();

  for (unsigned i = 0; i < menu.MAX_ITEMS; ++i) {
    if (buttons.size() >= buttons.max_size())
      continue;

    const auto &menuItem = menu[i];
    if (!menuItem.IsDefined())
      continue;

    char buffer[100];
    const auto expanded =
      ButtonLabel::Expand(menuItem.label, std::span{buffer});
    if (!expanded.visible)
      continue;

    PixelRect button_rc;
    button_rc.left = 0;
    button_rc.top = 0;
    button_rc.right = Layout::Scale(80);
    button_rc.bottom = Layout::Scale(30);

    const unsigned slot = n_slots++;
    slots[slot].menu_index = i;
    slots[slot].event = menuItem.event;
    slots[slot].enabled = expanded.enabled;
    slots[slot].caption = expanded.text;

    auto &button = buttons.emplace_back(*this, slot, grid_view, button_rc,
                                        button_style,
                                        std::make_unique<QuickMenuButtonRenderer>(dialog_look,
                                                                                  expanded.text));
    button.SetEnabled(expanded.enabled);

    grid_view.AddItem(button);
  }

  LayoutFrame();
  UpdateCaption();
}

unsigned
QuickMenu::HoldFade(unsigned index) const noexcept
{
  const bool holding = !press_moved && carried < 0 &&
    ((int)index == press_index ||
     ((int)index == hold_index &&
      (hold_timer.IsPending() || hold_armed)));
  if (!holding)
    return 0;

  if (HasEPaper() || IsSlowCPU())
    return hold_armed ? 256 : 0;

  return InfoBoxArrange::LongPressFade(hold_start);
}

void
QuickMenu::ShowSlot(unsigned i) noexcept
{
  static_cast<QuickMenuButtonRenderer &>(buttons[i].GetRenderer())
    .SetCaption(slots[i].caption);

  /* SetEnabled(false) cancels the window and drops mouse capture.
     Leave the flags alone while a finger is down on a card. */
  if (press_index < 0) {
    updating_slot = true;
    buttons[i].SetEnabled(slots[i].enabled);
    updating_slot = false;
  }
  buttons[i].Invalidate();
}

void
QuickMenu::Snapshot() noexcept
{
  for (unsigned i = 0; i < Menu::MAX_ITEMS; ++i)
    menu_snapshot[i] = menu[i];
  for (unsigned i = 0; i < n_slots; ++i)
    slot_snapshot[i] = slots[i];
  have_snapshot = true;
}

void
QuickMenu::RestoreSnapshot() noexcept
{
  if (!have_snapshot)
    return;

  for (unsigned i = 0; i < Menu::MAX_ITEMS; ++i)
    menu.Set(i, menu_snapshot[i]);
  for (unsigned i = 0; i < n_slots; ++i) {
    slots[i] = slot_snapshot[i];
    ShowSlot(i);
  }
  have_snapshot = false;
}

int
QuickMenu::FindSlot(PixelPoint p) const noexcept
{
  for (unsigned i = 0; i < n_slots; ++i) {
    if (!buttons[i].IsVisible() || (int)i == press_index)
      continue;
    if (buttons[i].GetPosition().Contains(p))
      return i;
  }
  return -1;
}

void
QuickMenu::FollowPointer(PixelPoint p) noexcept
{
  if (!card_floating || press_index < 0)
    return;

  drag_at = p;
  GetGrid().Invalidate();
}

void
QuickMenu::ShowDragPage(unsigned page) noexcept
{
  if (press_index < 0)
    return;

  /* RefreshLayout() would follow keyboard focus back to the
     grabbed card's old page.  Capture is on the grid, so hiding
     that button keeps the finger. */
  auto &grid = GetGrid();
  grid.SetCurrentPage(page);
  grid.RefreshLayout(false);
  grid.Invalidate();
  UpdateCaption();
}

void
QuickMenu::MaybeTurnPage(PixelPoint p) noexcept
{
  if (!card_floating || press_index < 0)
    return;

  auto &grid = GetGrid();
  const PixelRect rc = grid.GetClientRect();
  if (rc.Contains(p)) {
    page_turn_ready = true;
    return;
  }

  /* The bar is below the grid.  The arrows turn a page; Save and
     Cancel do not.  The left and right edges do too. */
  PixelPoint frame_p = p;
  const PixelRect grid_pos = grid.GetPosition();
  frame_p.x += grid_pos.left;
  frame_p.y += grid_pos.top;
  const bool left = p.x < rc.left ||
    (previous_button && previous_button->IsVisible() &&
     previous_button->GetPosition().Contains(frame_p));
  const bool right = p.x >= rc.right ||
    (next_button && next_button->IsVisible() &&
     next_button->GetPosition().Contains(frame_p));
  if (!page_turn_ready || (!left && !right))
    return;

  const unsigned page_size = std::max(1u, grid.GetPageSize());
  if (page_size >= n_slots)
    return;

  const unsigned page = grid.GetCurrentPage();
  const unsigned last = (n_slots - 1) / page_size;
  if (left) {
    if (page == 0)
      return;
    ShowDragPage(page - 1);
  } else if (page < last) {
    ShowDragPage(page + 1);
  } else
    return;

  page_turn_ready = false;
}

void
QuickMenu::ReleaseDrag() noexcept
{
  if (!card_floating)
    return;

  card_floating = false;
  /* Follow focus: a drop that never hit a slot returns to the
     page the card came from. */
  GetGrid().RefreshLayout();
}

void
QuickMenu::Exchange(unsigned a, unsigned b) noexcept
{
  if (a == b || a >= n_slots || b >= n_slots)
    return;

  /* the painted card keeps following the finger; this only swaps
     what the slots contain */
  menu.Exchange(slots[a].menu_index, slots[b].menu_index);
  std::swap(slots[a].event, slots[b].event);
  std::swap(slots[a].enabled, slots[b].enabled);
  std::swap(slots[a].caption, slots[b].caption);

  const auto follow = [a, b](int &index) noexcept {
    if (index == (int)a)
      index = (int)b;
    else if (index == (int)b)
      index = (int)a;
  };
  follow(press_index);
  follow(carried);
  follow(return_index);

  ShowSlot(a);
  ShowSlot(b);
}

void
QuickMenu::Activate(unsigned index) noexcept
{
  if (rearranging || carried >= 0 ||
      index >= n_slots || !slots[index].enabled)
    return;

  clicked_event = slots[index].event;
  dialog.SetModalResult(mrOK);
}

void
QuickMenu::EnterRearrange(unsigned index) noexcept
{
  for (unsigned i = 0; i < Menu::MAX_ITEMS; ++i)
    session_menu[i] = menu[i];
  for (unsigned i = 0; i < n_slots; ++i)
    session_slots[i] = slots[i];
  order_dirty = false;

  rearranging = true;
  if (index < n_slots)
    buttons[index].SetFocus();
  UpdateCaption();
  for (unsigned i = 0; i < n_slots; ++i)
    ShowSlot(i);
}

void
QuickMenu::SaveRearrange() noexcept
{
  /* An unfinished drag is not a completed swap.  Restoring it
     first keeps the profile and the cards on the same order. */
  if (press_index >= 0)
    CancelPointer();
  CommitOrder();
  LeaveRearrange();
}

void
QuickMenu::CancelRearrange() noexcept
{
  if (!rearranging)
    return;

  if (press_index >= 0)
    CancelPointer();

  for (unsigned i = 0; i < Menu::MAX_ITEMS; ++i)
    menu.Set(i, session_menu[i]);
  for (unsigned i = 0; i < n_slots; ++i)
    slots[i] = session_slots[i];
  order_dirty = false;
  LeaveRearrange();
}

void
QuickMenu::CommitOrder() noexcept
{
  if (!order_dirty)
    return;

  SaveQuickMenuOrder(menu);
  order_dirty = false;
}

void
QuickMenu::LeaveRearrange() noexcept
{
  if (!rearranging)
    return;

  /* a finger still down belongs to this gesture; dropping it
     restores the order from when the press started */
  if (press_index >= 0)
    CancelPointer();

  DropCarry();
  rearranging = false;
  UpdateCaption();
  for (unsigned i = 0; i < n_slots; ++i)
    ShowSlot(i);
  FocusSelection();
}

void
QuickMenu::Take(unsigned index) noexcept
{
  if (!rearranging || index >= n_slots)
    return;

  carried = index;
  ShowSlot(index);
}

bool
QuickMenu::BeginPointer(unsigned index, PixelPoint p) noexcept
{
  if (index >= n_slots || !slots[index].enabled)
    return false;

  DropCarry();
  Snapshot();
  press_index = index;
  press_origin = p;
  press_moved = false;
  page_turn_ready = true;
  if (!rearranging) {
    hold_index = index;
    hold_armed = false;
    hold_timer.Schedule(InfoBoxArrange::LONG_PRESS);
    StartHoldFade();
  }
  ShowSlot(index);
  return true;
}

void
QuickMenu::MovePointer(PixelPoint p) noexcept
{
  if (press_index < 0)
    return;

  if (!press_moved) {
    if (!InfoBoxArrange::PastTouchSlop(p, press_origin))
      return;

    /* before the hold is armed, movement cancels it.  Afterwards
       only sliding off the card cancels, on lift. */
    if (!rearranging) {
      if (!hold_armed) {
        press_moved = true;
        hold_timer.Cancel();
        StopHoldFade();
        ShowSlot(unsigned(press_index));
      }
      return;
    }

    press_moved = true;
    PlayHapticFeedback();
    /* once the card follows the finger, the hold glow stops */
    StopHoldFade();
    card_anchor = buttons[press_index].GetPosition();
    drag_at = p;
    card_floating = true;
    ShowSlot(unsigned(press_index));
  }

  if (!rearranging)
    return;

  MaybeTurnPage(p);
  const int hit = FindSlot(p);
  if (hit >= 0 && hit != press_index) {
    Exchange(press_index, hit);
  }
  FollowPointer(p);
}

bool
QuickMenu::EndPointer(bool inside) noexcept
{
  const bool moved = press_moved;
  const bool armed = hold_armed;
  const int index = press_index;
  /* The timer may still be queued behind this release.  The
     elapsed time is what makes a finished hold. */
  const bool held = !moved && index >= 0 &&
    (armed ||
     std::chrono::steady_clock::now() - hold_start >=
     InfoBoxArrange::LONG_PRESS);

  press_index = -1;
  press_moved = false;
  hold_armed = false;
  hold_timer.Cancel();
  have_snapshot = false;
  StopHoldFade();
  for (unsigned i = 0; i < n_slots; ++i)
    ShowSlot(i);

  if (!rearranging) {
    if (held && inside)
      EnterRearrange(unsigned(index));
    /* a finished hold enters rearrange; movement cancelled it.
       Either way the command does not run.  A still short tap does. */
    return held || moved;
  }

  if (index >= 0 && index < (int)n_slots) {
    /* The halo follows the card that was moved, including when that
       slot is disabled and cannot take window focus. */
    Select(unsigned(index));
    buttons[index].SetFocus();
  }
  ReleaseDrag();
  if (moved)
    order_dirty = true;
  return true;
}

void
QuickMenu::FinishPointer(PixelPoint p) noexcept
{
  const int index = press_index;
  /* EndPointer releases the drag and the layout follows focus,
     which moves the slot.  Test the lift against the rect first. */
  const bool inside = index >= 0 &&
    buttons[index].GetPosition().Contains(p);
  const bool swallow = EndPointer(inside);
  if (!swallow && inside && buttons[index].IsEnabled())
    buttons[index].Click();
}

void
QuickMenu::PaintDraggedCard(Canvas &canvas) noexcept
{
  if (!card_floating || press_index < 0)
    return;

#ifdef ENABLE_OPENGL
  /* The card follows the finger to the edge.  Clip it to the grid
     so it does not paint the title or the button row.  The hold
     fill is already finished, so this scissor is not nested. */
  const GLCanvasScissor clip{canvas};
#endif

  PixelRect rc = card_anchor;
  rc.Offset(drag_at.x - press_origin.x, drag_at.y - press_origin.y);
  static_cast<QuickMenuButtonRenderer &>(buttons[press_index].GetRenderer())
    .DrawFace(canvas, rc, ButtonState::PRESSED, 0, false);
}

void
QuickMenu::CancelPointer() noexcept
{
  /* SetEnabled() cancels the window.  That must not walk the slots
     again, or a disabled button recurses until the stack overflows. */
  if (updating_slot)
    return;

  /* Escape cancels the gesture without a mouse-up, and the grid
     would keep the capture. */
  ReleaseGridCapture();

  hold_timer.Cancel();
  hold_armed = false;
  StopHoldFade();

  if (press_index < 0 && !press_moved) {
    if (hold_index >= 0)
      ShowSlot(unsigned(hold_index));
    hold_index = -1;
    return;
  }

  if (press_moved)
    RestoreSnapshot();
  press_index = -1;
  press_moved = false;
  for (unsigned i = 0; i < n_slots; ++i)
    ShowSlot(i);
  ReleaseDrag();
}

void
QuickMenu::CancelKeyHold(unsigned index) noexcept
{
  if (hold_index != (int)index)
    return;

  hold_timer.Cancel();
  hold_armed = false;
  hold_index = -1;
  StopHoldFade();
  ShowSlot(index);
}

void
QuickMenu::BeginKeyHold(unsigned index) noexcept
{
  hold_index = index;
  hold_armed = false;
  hold_timer.Schedule(InfoBoxArrange::LONG_PRESS);
  StartHoldFade();
  ShowSlot(index);
}

void
QuickMenu::StartHoldFade() noexcept
{
  hold_start = std::chrono::steady_clock::now();
  if (!HasEPaper() && !IsSlowCPU())
    fade_timer.Schedule(InfoBoxArrange::TAP);
}

void
QuickMenu::StopHoldFade() noexcept
{
  fade_timer.Cancel();
}

void
QuickMenu::OnHoldFade() noexcept
{
  const int i = press_index >= 0 ? press_index : hold_index;
  if (i < 0 || press_moved || carried >= 0) {
    fade_timer.Cancel();
    return;
  }

  ShowSlot(unsigned(i));

  const auto elapsed = std::chrono::steady_clock::now() - hold_start;
  if (elapsed >= InfoBoxArrange::LONG_PRESS)
    fade_timer.Cancel();
  else
    fade_timer.Schedule(InfoBoxArrange::LONG_PRESS_FADE);
}

void
QuickMenu::OnKeyHoldArmed() noexcept
{
  hold_armed = true;
  PlayHapticFeedback(HapticFeedbackType::LONG_PRESS);
  if (hold_index >= 0)
    ShowSlot(unsigned(hold_index));
}

bool
QuickMenu::FinishKeyHold(unsigned index) noexcept
{
  hold_timer.Cancel();
  StopHoldFade();
  const bool armed = hold_armed && hold_index == (int)index;
  hold_armed = false;
  if (!armed) {
    if (hold_index >= 0)
      ShowSlot(unsigned(hold_index));
    hold_index = -1;
    return false;
  }

  hold_index = -1;
  EnterRearrange(index);
  return true;
}

void
QuickMenu::DropCarry() noexcept
{
  hold_timer.Cancel();
  hold_armed = false;
  hold_index = -1;
  StopHoldFade();
  const int was = carried;
  carried = -1;
  if (was >= 0)
    ShowSlot(was);
}

bool
QuickMenu::MoveCarried(unsigned key_code) noexcept
{
  if (carried < 0)
    return false;

  const unsigned cols = std::max(1u, GetGrid().GetNumColumns());
  const unsigned col = unsigned(carried) % cols;
  int dest = carried;

  switch (key_code) {
  case KEY_LEFT:
    if (col > 0)
      dest = carried - 1;
    break;

  case KEY_RIGHT:
    if (col + 1 < cols && carried + 1 < (int)n_slots)
      dest = carried + 1;
    break;

  case KEY_UP:
    if (carried >= (int)cols)
      dest = carried - (int)cols;
    break;

  case KEY_DOWN:
    if (carried + (int)cols < (int)n_slots)
      dest = carried + (int)cols;
    break;

  default:
    return false;
  }

  if (dest != carried) {
    Exchange(unsigned(carried), unsigned(dest));
    buttons[carried].SetFocus();
    GetGrid().RefreshLayout();
    order_dirty = true;
    UpdateCaption();
  }
  return true;
}

const unsigned QuickMenu::DESIRED_COLUMN_WIDTH = Layout::PtScale(160);

void
QuickMenu::CalculateColumnWidth(unsigned available_width) noexcept
{
  unsigned num_cols = std::max(MIN_COLUMNS,
                               std::min(DESIRED_COLUMNS,
                                       available_width / DESIRED_COLUMN_WIDTH));
  if (num_cols == 0) num_cols = 1;
  column_width = available_width / num_cols;
}

void
QuickMenu::NavigatePage(GridView::Direction direction) noexcept
{
  if (!IsWindowReady())
    return;
  auto &grid_view = GetGrid();
  grid_view.RefreshLayout();
  grid_view.ShowNextPage(direction);
  Focus();
  UpdateCaption();
}

QuickMenuGrid &
QuickMenu::GetGrid() noexcept
{
  return static_cast<QuickMenuFrame &>(WindowWidget::GetWindow()).GetGrid();
}

void
QuickMenu::LayoutBar(const PixelRect &rc) noexcept
{
  if (!previous_button)
    return;

  Button *shown[4];
  unsigned n = 0;
  shown[n++] = previous_button.get();
  shown[n++] = next_button.get();
  if (rearranging) {
    shown[n++] = save_button.get();
    shown[n++] = cancel_button.get();
    save_button->Show();
    cancel_button->Show();
    close_button->Hide();
  } else {
    shown[n++] = close_button.get();
    save_button->Hide();
    cancel_button->Hide();
    close_button->Show();
  }

  if (rc.GetWidth() <= 0 || rc.GetHeight() <= 0)
    return;

  for (unsigned i = 0; i < n; ++i) {
    PixelRect b = rc;
    b.left = rc.left + (int)(rc.GetWidth() * i / n);
    b.right = rc.left + (int)(rc.GetWidth() * (i + 1) / n);
    if (b.left >= b.right)
      continue;
    shown[i]->Move(b);
  }
}

void
QuickMenu::LayoutFrame() noexcept
{
  if (!IsDefined())
    return;

  auto &frame = static_cast<QuickMenuFrame &>(WindowWidget::GetWindow());
  const PixelRect rc = frame.GetClientRect();
  if (rc.GetWidth() < 1 || rc.GetHeight() < 2)
    return;

  unsigned bar = Layout::GetMaximumControlHeight();
  if (bar > rc.GetHeight() / 2)
    bar = std::max(1u, rc.GetHeight() / 2);

  PixelRect grid_rc = rc;
  grid_rc.bottom = rc.bottom - (int)bar;
  if (grid_rc.GetHeight() < 1)
    grid_rc.bottom = grid_rc.top + 1;

  auto &grid = frame.GetGrid();
  if (grid.IsDefined()) {
    const unsigned drag_page = grid.GetCurrentPage();
    grid.Move(grid_rc);
    if (column_width > 0)
      grid.SetColumnWidth(column_width);
    /* Move() can resize the grid, and that follows focus back to
       the grabbed card's page.  Keep the page the drag selected. */
    if (card_floating)
      grid.SetCurrentPage(drag_page);
    grid.RefreshLayout(!card_floating);
  }

  LayoutBar(PixelRect(rc.left, grid_rc.bottom, rc.right, rc.bottom));
}

void
QuickMenu::ApplyGrid(const PixelRect &rc, bool show) noexcept
{
  CalculateColumnWidth(rc.GetWidth());

  if (show)
    WindowWidget::Show(rc);
  else
    WindowWidget::Move(rc);

  LayoutFrame();
  UpdateCaption();
}

void
QuickMenu::Show(const PixelRect &rc) noexcept
{
  ApplyGrid(rc, true);
}

void
QuickMenu::Move(const PixelRect &rc) noexcept
{
  ApplyGrid(rc, false);
}



void
QuickMenu::UpdateCaption() noexcept
{
  auto &grid_view = GetGrid();
  StaticString<80> buffer;
  unsigned pageSize = grid_view.GetNumColumns() * grid_view.GetNumRows();
  unsigned lastPage = std::max<unsigned>(1, DivideRoundUp(buttons.size(), pageSize));
  unsigned currentPage = std::min(grid_view.GetCurrentPage(), lastPage - 1u);

  const char *title = rearranging
    ? _("Arrange Quick Menu")
    : _("Quick menu");
  if (lastPage > 1)
    buffer.Format("%s  %d/%d", title, currentPage + 1, lastPage);
  else
    buffer = title;
  dialog.SetCaption(buffer);

  if (previous_button)
    previous_button->SetEnabled(lastPage > 1);
  if (next_button)
    next_button->SetEnabled(lastPage > 1);

  LayoutFrame();
}

bool
QuickMenu::SetFocus() noexcept
{
  auto &grid_view = GetGrid();

  grid_view.RefreshLayout();

  unsigned numColumns = grid_view.GetNumColumns();
  unsigned numRows = grid_view.GetNumRows();
  unsigned pageSize = numColumns * numRows;
  unsigned lastPage = buttons.size() > 0
    ? DivideRoundUp(buttons.size(), pageSize) - 1
    : 0;
  unsigned currentPage = std::min(grid_view.GetCurrentPage(), lastPage);
  unsigned currentPageSize = currentPage == lastPage
    ? buttons.size() % pageSize
    : pageSize;
  if (currentPageSize == 0 && buttons.size() > 0)
    currentPageSize = pageSize;
  
  unsigned maxRowsOnPage = DivideRoundUp(currentPageSize, numColumns);
  unsigned centerCol = numColumns / 2;
  unsigned centerRow = maxRowsOnPage / 2;

  const unsigned pageStart = currentPage * pageSize;
  const unsigned pageEnd = std::min(pageStart + currentPageSize, (unsigned)buttons.size());
  unsigned focusIndex = buttons.size(); // not found

  auto is_focusable = [](const Button &b) noexcept {
    return b.IsVisible() && b.IsEnabled() && b.IsTabStop();
  };

  auto manhattan = [numColumns, pageSize](unsigned idx, unsigned cCol, unsigned cRow) noexcept {
    unsigned pagePos = idx % pageSize;
    unsigned col = pagePos % numColumns;
    unsigned row = pagePos / numColumns;
    return std::abs((int)col - (int)cCol) + std::abs((int)row - (int)cRow);
  };

  int bestDist = INT_MAX;
  for (unsigned i = pageStart; i < pageEnd; ++i) {
    if (!is_focusable(buttons[i]))
      continue;
    int dist = manhattan(i, centerCol, centerRow);
    if (dist < bestDist) {
      bestDist = dist;
      focusIndex = i;
      if (dist == 0) break; // perfect center, stop searching
    }
  }

  if (focusIndex >= buttons.size()) {
    for (unsigned page = 0; page <= lastPage; ++page) {
      unsigned pStart = page * pageSize;
      unsigned pSize = page == lastPage ? buttons.size() % pageSize : pageSize;
      if (pSize == 0 && buttons.size() > 0)
        pSize = pageSize;
      unsigned pEnd = std::min(pStart + pSize, (unsigned)buttons.size());
      for (unsigned i = pStart; i < pEnd; ++i) {
        if (is_focusable(buttons[i])) {
          while (grid_view.GetCurrentPage() != page) {
            if (grid_view.GetCurrentPage() < page)
              grid_view.ShowNextPage(GridView::Direction::RIGHT);
            else
              grid_view.ShowNextPage(GridView::Direction::LEFT);
          }
          buttons[i].SetFocus();
          return true;
        }
      }
    }
    return false;
  }

  buttons[focusIndex].SetFocus();
  return true;
}

void
QuickMenu::Select(unsigned index) noexcept
{
  if (selected == (int)index)
    return;

  const int previous = selected;
  selected = index;
  if (previous >= 0 && previous < (int)n_slots)
    buttons[previous].Invalidate();
}

void
QuickMenu::FocusSelection() noexcept
{
  if (selected >= 0 && selected < (int)n_slots &&
      buttons[selected].IsEnabled()) {
    buttons[selected].SetFocus();
    return;
  }

  SetFocus();
}

void
QuickMenu::ReleaseGridCapture() noexcept
{
  if (IsDefined())
    GetGrid().ReleaseCapture();
}

bool
QuickMenu::OnBarKey(unsigned key_code) noexcept
{
  Button *shown[4];
  unsigned n = 0;
  const auto add = [&](Button *button) noexcept {
    if (button != nullptr && button->IsVisible())
      shown[n++] = button;
  };
  add(previous_button.get());
  add(next_button.get());
  if (rearranging) {
    add(save_button.get());
    add(cancel_button.get());
  } else
    add(close_button.get());

  unsigned index = n;
  for (unsigned i = 0; i < n; ++i)
    if (shown[i]->HasFocus())
      index = i;
  if (index == n)
    return false;

  switch (key_code) {
  case KEY_LEFT:
    if (index > 0)
      shown[index - 1]->SetFocus();
    return true;

  case KEY_RIGHT:
    if (index + 1 < n)
      shown[index + 1]->SetFocus();
    return true;

  case KEY_UP:
    FocusSelection();
    return true;

  case KEY_DOWN:
    return true;

  default:
    return false;
  }
}

bool
QuickMenu::DownLeavesPage() noexcept
{
  auto &grid = GetGrid();
  const int focus = grid.GetIndexOfItemInFocus();
  if (focus < 0)
    return false;

  const unsigned cols = std::max(1u, grid.GetNumColumns());
  const unsigned page_size = std::max(1u, grid.GetPageSize());
  const unsigned page_end = std::min(
    n_slots, (grid.GetCurrentPage() + 1) * page_size);
  return (unsigned)focus + cols >= page_end;
}

bool
QuickMenu::FocusAction() noexcept
{
  Button *button = rearranging ? save_button.get() : close_button.get();
  if (button == nullptr || !button->IsVisible())
    return false;

  button->SetFocus();
  return true;
}

bool
QuickMenu::KeyPress(unsigned key_code) noexcept
{
  /* Close is hidden; Escape is Cancel and stays in the menu. */
  if (key_code == KEY_ESCAPE && rearranging) {
    CancelRearrange();
    return true;
  }

  /* Swallow Enter while it is already down.  The focused card may
     have changed, and that card must not see the repeat. */
  if (key_code == KEY_RETURN && return_down)
    return true;

  /* A carried card takes the arrows.  The widget sees them before
     the focused button does. */
  if (MoveCarried(key_code))
    return true;

  if (OnBarKey(key_code))
    return true;

  switch (key_code) {
  case KEY_LEFT:
  case KEY_RIGHT:
  case KEY_UP:
  case KEY_DOWN:
  case KEY_MENU:
    break;
  default:
    return false;
  }

  auto &grid_view = GetGrid();
  /* Arrows move the highlighted card.  Down from the last row
     reaches Save or Close. */
  if (key_code == KEY_DOWN && DownLeavesPage() && FocusAction()) {
    UpdateCaption();
    return true;
  }

  if (grid_view.GetIndexOfItemInFocus() < 0)
    FocusSelection();

  switch (key_code) {
  case KEY_LEFT:
    grid_view.MoveFocus(GridView::Direction::LEFT);
    break;

  case KEY_RIGHT:
    grid_view.MoveFocus(GridView::Direction::RIGHT);
    break;

  case KEY_UP:
    grid_view.MoveFocus(GridView::Direction::UP);
    break;

  case KEY_DOWN:
    grid_view.MoveFocus(GridView::Direction::DOWN);
    break;

  case KEY_MENU:
    grid_view.ShowNextPage();
    SetFocus();
    break;

  default:
    return false;
  }

  UpdateCaption();
  return true;
}

class QuickMenuDialog final : public WidgetDialog {
  QuickMenu *quick_menu_widget = nullptr;

public:
  QuickMenuDialog(Full, UI::SingleWindow &parent, const DialogLook &look,
                  const char *caption) noexcept
    :WidgetDialog(Full{}, parent, look, caption) {}

  template<typename... Args>
  void SetWidget(Args&&... args) {
    auto widget = std::make_unique<QuickMenu>(std::forward<Args>(args)...);
    quick_menu_widget = widget.get();
    FinishPreliminary(std::move(widget));
  }

  // Intentionally hides WidgetDialog::GetWidget() to return QuickMenu&
  // instead of Widget& for type-specific behavior
  QuickMenu &GetWidget() noexcept {
    return *quick_menu_widget;
  }

  // Intentionally hides WndForm::ShowModal() to provide custom modal
  // behavior with auto-sizing and button layout
  int ShowModal() {
    if (IsAutoSize())
      AutoSize();
    else
      widget.Move(buttons.BottomLayout());

    widget.Show();
    int result = WndForm::ShowModal();
    widget.Hide();
    return result;
  }

protected:
  void OnResize(PixelSize new_size) noexcept override {
    WndForm::OnResize(new_size);

    if (IsAutoSize())
      return;

    widget.Move(buttons.BottomLayout());
  }
};

void
QuickMenuFrame::OnResize(PixelSize new_size) noexcept
{
  PanelControl::OnResize(new_size);
  menu.LayoutFrame();
}

bool
QuickMenuGrid::OnMouseMove(PixelPoint p, unsigned keys) noexcept
{
  if (owner.press_index < 0)
    return GridView::OnMouseMove(p, keys);

  owner.MovePointer(p);
  return true;
}

bool
QuickMenuGrid::OnMouseUp(PixelPoint p) noexcept
{
  if (owner.press_index < 0)
    return GridView::OnMouseUp(p);

  ReleaseCapture();
  owner.FinishPointer(p);
  return true;
}

void
QuickMenuGrid::OnCancelMode() noexcept
{
  ReleaseCapture();
  owner.CancelPointer();
  GridView::OnCancelMode();
}

void
QuickMenuGrid::OnPaint(Canvas &canvas) noexcept
{
  ContainerWindow::OnPaint(canvas);
  owner.PaintDraggedCard(canvas);
}

static int
ShowQuickMenu(UI::SingleWindow &parent, Menu &menu) noexcept
{
  ApplyQuickMenuOrder(menu);

  const auto &dialog_look = UIGlobals::GetDialogLook();

  QuickMenuDialog dialog(WidgetDialog::Full{},
                         parent,
                         dialog_look, nullptr);

  dialog.SetWidget(dialog, menu);
  dialog.PrepareWidget();

  const int result = dialog.ShowModal();
  /* Power and other modal exits skip Escape.  An unsaved arrange
     session must not stay in the shared menu. */
  auto &quick_menu = dialog.GetWidget();
  if (quick_menu.IsRearranging())
    quick_menu.CancelRearrange();
  if (result != mrOK)
    return -1;

  return dialog.GetWidget().clicked_event;
}

void
dlgQuickMenuShowModal(UI::SingleWindow &parent) noexcept
{
  auto *menu = InputEvents::GetMenu("RemoteStick");
  if (menu == nullptr)
    return;

  const int event = ShowQuickMenu(parent, *menu);
  if (event >= 0)
    InputEvents::ProcessEvent(event);
}
