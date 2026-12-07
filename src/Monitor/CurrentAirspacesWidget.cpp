// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "CurrentAirspacesWidget.hpp"
#include "AirspaceWarningMonitor.hpp"
#include "Airspace/ProtectedAirspaceWarningManager.hpp"
#include "Dialogs/Airspace/Airspace.hpp"
#include "Engine/Airspace/AbstractAirspace.hpp"
#include "Engine/Airspace/AirspaceWarning.hpp"
#include "Engine/Airspace/AirspaceWarningManager.hpp"
#include "Formatter/AirspaceFormatter.hpp"
#include "Form/Button.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "Look/AirspaceLook.hpp"
#include "Asset.hpp"
#include "Look/Colors.hpp"
#include "Look/DialogLook.hpp"
#include "Look/MapLook.hpp"
#include "Renderer/AirspacePreviewRenderer.hpp"
#include "Renderer/AirspaceWarningStatusRenderer.hpp"
#include "Screen/Layout.hpp"
#include "UIGlobals.hpp"
#include "ui/canvas/Canvas.hpp"
#include "ui/event/KeyCode.hpp"
#include "ui/window/ContainerWindow.hpp"
#include <fmt/format.h>

#include <cassert>
#include <memory>

namespace {

static const Font &
GetRowFont() noexcept
{
  return UIGlobals::GetDialogLook().bold_font;
}

class AirspaceRowsWindow final : public ContainerWindow {
  CurrentAirspacesWidget &widget;
  ProtectedAirspaceWarningManager &manager;

  std::array<CurrentAirspacesWidget::Entry, 2> entries;
  unsigned n_entries;

  /* A revoke button is created only for Cleared entries. */
  std::array<std::unique_ptr<Button>, 2> revoke_buttons;

  /** Row whose Revoke button is highlighted, or -1. */
  int focused = -1;

  unsigned row_height = 0;
  unsigned status_column_width = 0;
  /** Row touched on press.  Lift-off opens details only if still here. */
  int pressed_row = -1;

public:
  AirspaceRowsWindow(CurrentAirspacesWidget &_widget,
                     ProtectedAirspaceWarningManager &_manager,
                     std::span<const CurrentAirspacesWidget::Entry> _entries)
    noexcept
    :widget(_widget), manager(_manager),
     n_entries(_entries.size())
  {
    assert(!_entries.empty());
    assert(_entries.size() <= entries.size());
    for (unsigned i = 0; i < n_entries; ++i)
      entries[i] = _entries[i];
  }

  void Create(ContainerWindow &parent, const PixelRect &rc) noexcept {
    const Font &font = GetRowFont();
    /* Compact single-line rows, smaller than the warning
       monitor (which uses GetMinimumControlHeight). */
    row_height = font.GetHeight() + Layout::GetTextPadding();

    status_column_width =
      (unsigned)AirspaceWarningStatusWidth(font);

    WindowStyle style;
    style.Hide();
    style.ControlParent();
    ContainerWindow::Create(parent, rc, style);

    LayoutChildren();
  }

  /** Highlight the first Revoke button.  False if there is none. */
  bool FocusFirstRevoke() noexcept {
    const int first = NextRevoke(0, 1);
    if (first < 0)
      return false;

    Select(first);
    return true;
  }

  /**
   * KEY_LEFT / KEY_RIGHT move between Revoke buttons and stop at the
   * ends.  KEY_RETURN clears the highlight and presses the button
   * (the click may delete this window).  KEY_ESCAPE drops the
   * highlight.  Other keys are not handled.
   */
  bool KeyPress(unsigned key_code) noexcept {
    if (focused < 0)
      return false;

    switch (key_code) {
    case KEY_LEFT:
      if (const int prev = NextRevoke(focused - 1, -1); prev >= 0)
        Select(prev);
      return true;

    case KEY_RIGHT:
      if (const int next = NextRevoke(focused + 1, 1); next >= 0)
        Select(next);
      return true;

    case KEY_RETURN: {
      Button *button = revoke_buttons[unsigned(focused)].get();
      if (button == nullptr)
        return true;

      /* RevokeClearance() can delete this window inside the click. */
      Select(-1);
      button->Click();
      return true;
    }

    case KEY_ESCAPE:
      Select(-1);
      return true;

    default:
      return false;
    }
  }

  [[gnu::pure]]
  unsigned GetPreferredHeight() const noexcept {
    return row_height * n_entries;
  }

protected:
  void OnResize(PixelSize new_size) noexcept override {
    ContainerWindow::OnResize(new_size);
    LayoutChildren();
  }

  void OnPaint(Canvas &canvas) noexcept override {
    const PixelRect client_rc = GetClientRect();
    const DialogLook &dialog_look = UIGlobals::GetDialogLook();
    canvas.DrawFilledRectangle(client_rc, dialog_look.background_color);

    for (unsigned i = 0; i < n_entries; ++i)
      PaintRow(canvas, i);

    ContainerWindow::OnPaint(canvas);
  }

  bool OnMouseDown(PixelPoint p) noexcept override {
    if (ContainerWindow::OnMouseDown(p))
      return true;

    pressed_row = RowAt(p);
    if (pressed_row < 0)
      return false;

    SetCapture();
    return true;
  }

  bool OnMouseUp(PixelPoint p) noexcept override {
    const int row = pressed_row;
    pressed_row = -1;
    if (row < 0)
      return ContainerWindow::OnMouseUp(p);

    ReleaseCapture();
    if (RowAt(p) == row)
      dlgAirspaceDetails(entries[row].airspace, &manager);
    return true;
  }

  bool OnMouseMove(PixelPoint p, unsigned keys) noexcept override {
    if (pressed_row >= 0 && RowAt(p) != pressed_row)
      pressed_row = -1;
    return ContainerWindow::OnMouseMove(p, keys);
  }

  void OnCancelMode() noexcept override {
    if (pressed_row >= 0)
      ReleaseCapture();
    pressed_row = -1;
    ContainerWindow::OnCancelMode();
  }

private:
  [[nodiscard]]
  int RowAt(PixelPoint p) const noexcept {
    if (row_height == 0)
      return -1;

    const PixelRect client_rc = GetClientRect();
    const int rel_y = p.y - client_rc.top;
    if (rel_y < 0)
      return -1;

    const unsigned i = unsigned(rel_y) / row_height;
    if (i >= n_entries)
      return -1;
    return int(i);
  }

  bool HasRevoke(unsigned i) const noexcept {
    return entries[i].role == CurrentAirspacesWidget::Role::Cleared;
  }

  /** Next Revoke row at or after @p from, stepping by @p step. */
  int NextRevoke(int from, int step) const noexcept {
    for (int i = from; i >= 0 && unsigned(i) < n_entries; i += step)
      if (revoke_buttons[unsigned(i)] != nullptr)
        return i;
    return -1;
  }

  void Select(int index) noexcept {
    if (focused == index)
      return;

    if (focused >= 0 && revoke_buttons[unsigned(focused)] != nullptr)
      revoke_buttons[unsigned(focused)]->SetSelected(false);

    focused = index;

    if (focused >= 0 && revoke_buttons[unsigned(focused)] != nullptr)
      revoke_buttons[unsigned(focused)]->SetSelected(true);
  }

  PixelRect ComputeRowRect(unsigned i) const noexcept {
    PixelRect rc = GetClientRect();
    rc.top += i * row_height;
    rc.bottom = rc.top + row_height;
    return rc;
  }

  /** Right edge of the row reserved by the status badge column. */
  int GetStatusLeft() const noexcept {
    return GetClientRect().right - int(status_column_width);
  }

  PixelRect ComputeRevokeRect(unsigned i) const noexcept {
    PixelRect rc = ComputeRowRect(i);
    const unsigned padding = Layout::GetTextPadding();
    // Button sits immediately left of the status column
    const unsigned width = revoke_buttons[i] != nullptr
      ? revoke_buttons[i]->GetMinimumWidth()
      : 0u;
    rc.right = GetStatusLeft() - int(padding);
    rc.left = rc.right - int(width);
    rc.top += 1;
    rc.bottom -= 1;
    return rc;
  }

  void LayoutChildren() noexcept {
    if (row_height == 0)
      return;

    const DialogLook &dialog_look = UIGlobals::GetDialogLook();

    for (unsigned i = 0; i < n_entries; ++i) {
      if (!HasRevoke(i))
        continue;

      if (revoke_buttons[i] == nullptr) {
        /* Create at a placeholder rect; we resize immediately after
           construction once GetMinimumWidth() is meaningful. */
        ConstAirspacePtr airspace = entries[i].airspace;
        CurrentAirspacesWidget *widget_ptr = &widget;
        WindowStyle bstyle;
        bstyle.TabStop();
        revoke_buttons[i] = std::make_unique<Button>(
          *this, dialog_look.button, _("Revoke"),
          ComputeRowRect(i), bstyle,
          [airspace = std::move(airspace), widget_ptr]() {
            widget_ptr->RevokeClearance(airspace);
            /* widget_ptr (and this button) can be destroyed by the
               above call; do not touch anything past here. */
          });
      }

      revoke_buttons[i]->Move(ComputeRevokeRect(i));
    }
  }

  void PaintRow(Canvas &canvas, unsigned i) noexcept {
    const CurrentAirspacesWidget::Entry &entry = entries[i];
    const bool has_revoke = HasRevoke(i);
    const PixelRect row_rc = ComputeRowRect(i);
    const AbstractAirspace &airspace = *entry.airspace;
    const unsigned padding = Layout::GetTextPadding();
    const unsigned line_height = row_rc.GetHeight();

    PixelRect layout_rc = row_rc;

    /* Icon (left): small filled rectangle in airspace class colours. */
    {
      const AirspaceLook &airspace_look = UIGlobals::GetMapLook().airspace;
      const AirspaceRendererSettings &renderer_settings =
        CommonInterface::GetMapSettings().airspace;

      const AirspaceClass type = airspace.GetTypeOrClass();
      PixelRect icon_rc;
      icon_rc.left = layout_rc.left + padding;
      icon_rc.top = layout_rc.top + 1;
      icon_rc.right = layout_rc.left + line_height - padding;
      icon_rc.bottom = layout_rc.bottom - 1;

      const Color text_color = canvas.GetTextColor();
      if (AirspacePreviewRenderer::PrepareFill(canvas, type, airspace_look,
                                               renderer_settings)) {
        canvas.DrawRectangle(icon_rc);
        AirspacePreviewRenderer::UnprepareFill(canvas, text_color);
      }
      if (AirspacePreviewRenderer::PrepareOutline(canvas, type, airspace_look,
                                                  renderer_settings))
        canvas.DrawRectangle(icon_rc);

      layout_rc.left += line_height + padding;
    }

    canvas.Select(GetRowFont());
    canvas.SetBackgroundTransparent();

    // Status badge at the right edge of the row.
    PixelRect status_rc = row_rc;
    status_rc.left = status_rc.right - int(status_column_width);
    AirspaceWarningStatusBadge status;
    status.kind = entry.role == CurrentAirspacesWidget::Role::Suppressed
      ? AirspaceWarningStatusBadge::Kind::CoveredInside
      : AirspaceWarningStatusBadge::Kind::Cleared;

    // Reserve space on the right for the revoke button + status.
    layout_rc.right = status_rc.left - int(padding);
    if (has_revoke && revoke_buttons[i] != nullptr)
      layout_rc.right -=
        int(revoke_buttons[i]->GetMinimumWidth()) + int(padding);

    // Name + class/type (left), vertically centred.
    const DialogLook &dialog_look = UIGlobals::GetDialogLook();
    canvas.SetTextColor(IsDithered()
                        ? dialog_look.text_color
                        : AirspaceClearanceTextColor(dialog_look.dark_mode,
                                                     dialog_look.text_color));
    const auto text = fmt::format("{} {}", airspace.GetName(),
                                  AirspaceFormatter::GetClassOrType(airspace));
    const PixelSize text_size = canvas.CalcTextSize(text.c_str());
    const int text_y = layout_rc.top
      + (int(line_height) - int(text_size.height)) / 2;
    canvas.DrawClippedText({layout_rc.left, text_y},
                           layout_rc.GetWidth(), text.c_str());

    DrawAirspaceWarningStatus(canvas, GetRowFont(), status_rc, status);
  }
};

} // namespace

CurrentAirspacesWidget::CurrentAirspacesWidget(
    AirspaceWarningMonitor &_monitor,
    ProtectedAirspaceWarningManager &_manager,
    std::span<const Entry> _entries) noexcept
  :monitor(_monitor), manager(_manager),
   n_entries(_entries.size())
{
  assert(!_entries.empty());
  assert(_entries.size() <= entries.size());
  for (unsigned i = 0; i < n_entries; ++i)
    entries[i] = _entries[i];
}

CurrentAirspacesWidget::~CurrentAirspacesWidget() noexcept
{
  assert(monitor.current_widget == this);
  monitor.current_widget = nullptr;
}

bool
CurrentAirspacesWidget::Matches(std::span<const Entry> other) const noexcept
{
  if (other.size() != n_entries)
    return false;
  for (unsigned i = 0; i < n_entries; ++i)
    if (!(entries[i] == other[i]))
      return false;
  return true;
}

void
CurrentAirspacesWidget::RevokeClearance(ConstAirspacePtr airspace) noexcept
{
  if (!TrySetAirspaceClearance(manager, std::move(airspace), false))
    return;

  /* Let the monitor recompute and either replace this widget with one
     showing the remaining entries, or destroy if nothing is left. */
  monitor.Schedule();
  monitor.Check();
  /* 'this' may have been destroyed by Check(),
     do not access any members past this point. */
}

PixelSize
CurrentAirspacesWidget::GetMinimumSize() const noexcept
{
  const Font &font = UIGlobals::GetDialogLook().bold_font;
  const unsigned row_height = font.GetHeight() + Layout::GetTextPadding();
  return PixelSize(0u, row_height * n_entries);
}

PixelSize
CurrentAirspacesWidget::GetMaximumSize() const noexcept
{
  return GetMinimumSize();
}

bool
CurrentAirspacesWidget::FocusFirstButton() noexcept
{
  if (!IsDefined())
    return false;

  return static_cast<AirspaceRowsWindow &>(GetWindow()).FocusFirstRevoke();
}

bool
CurrentAirspacesWidget::KeyPress(unsigned key_code) noexcept
{
  if (!IsDefined())
    return false;

  return static_cast<AirspaceRowsWindow &>(GetWindow()).KeyPress(key_code);
}

void
CurrentAirspacesWidget::Prepare(ContainerWindow &parent,
                                const PixelRect &rc) noexcept
{
  auto window = std::make_unique<AirspaceRowsWindow>(
    *this, manager, std::span<const Entry>(entries.data(), n_entries));
  window->Create(parent, rc);
  SetWindow(std::move(window));
}

unsigned
CurrentAirspacesWidget::CollectEntries(
    const ProtectedAirspaceWarningManager &manager,
    std::array<Entry, 2> &out) noexcept
{
  /* Suppressed entries take precedence over cleared, and we have at
     most two rows. Collect suppressed first, then cleared. */

  Entry suppressed[2];
  unsigned n_suppressed = 0;
  Entry cleared[2];
  unsigned n_cleared = 0;

  const ProtectedAirspaceWarningManager::Lease lease(manager);
  for (auto it = lease->begin(), end = lease->end(); it != end; ++it) {
    const AirspaceWarning &w = *it;
    if (!w.IsInside())
      continue;
    if (w.HasExplicitAck())
      continue;

    if (w.IsCoveredByClearance()) {
      if (n_suppressed < 2)
        suppressed[n_suppressed++] = Entry{w.GetAirspacePtr(),
                                           Role::Suppressed};
    } else if (w.IsCleared()) {
      if (n_cleared < 2)
        cleared[n_cleared++] = Entry{w.GetAirspacePtr(), Role::Cleared};
    }
  }

  /* Trigger condition: at least one suppressed entry. */
  if (n_suppressed == 0)
    return 0;

  unsigned n = 0;
  for (unsigned i = 0; i < n_suppressed && n < 2; ++i)
    out[n++] = suppressed[i];
  for (unsigned i = 0; i < n_cleared && n < 2; ++i)
    out[n++] = cleared[i];

  return n;
}
