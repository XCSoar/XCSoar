// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Form/ButtonPanel.hpp"
#include "Renderer/ButtonRenderer.hpp"
#include "Renderer/TextButtonRenderer.hpp"
#include "Renderer/SymbolButtonRenderer.hpp"
#include "ui/window/ContainerWindow.hpp"
#include "Screen/Layout.hpp"
#include "ui/event/KeyCode.hpp"
#include "Asset.hpp"

#include <algorithm>

ButtonPanel::ButtonPanel(ContainerWindow &_parent,
                         const ButtonLook &_look) noexcept
  :parent(_parent), look(_look), selected_index(-1) {
  style.TabStop();
}

ButtonPanel::~ButtonPanel() noexcept
{
  for (const auto i : buttons)
    delete i;
}

PixelRect
ButtonPanel::UpdateLayout(const PixelRect rc) noexcept
{
  if (buttons.empty())
    return rc;

  const bool landscape = rc.GetWidth() > rc.GetHeight();
  return landscape
    ? LeftLayout(rc)
    : BottomLayout(rc);
}

PixelRect
ButtonPanel::UpdateLayout() noexcept
{
  return UpdateLayout(parent.GetClientRect());
}

static constexpr PixelRect dummy_rc = { 0, 0, 100, 40 };

Button *
ButtonPanel::Add(std::unique_ptr<ButtonRenderer> &&renderer,
                 Button::Callback callback) noexcept
{
  auto *button = new Button(parent, dummy_rc, style,
                            std::move(renderer), std::move(callback));
  button->SetCursorKeyGroup(this);
  keys[buttons.size()] = 0;
  buttons.append(button);

  return button;
}

Button *
ButtonPanel::Add(const char *caption,
                 Button::Callback callback,
                 SymbolRenderer::Icon icon) noexcept
{
  return Add(std::make_unique<TextButtonRenderer>(look, caption, icon),
             std::move(callback));
}

Button *
ButtonPanel::AddSymbol(const char *caption,
                       Button::Callback callback) noexcept
{
  return Add(std::make_unique<SymbolButtonRenderer>(look, caption),
             std::move(callback));
}

Button *
ButtonPanel::AddSymbol(SymbolRenderer::Icon icon,
                       Button::Callback callback) noexcept
{
  return Add(std::make_unique<SymbolButtonRenderer>(look, icon),
             std::move(callback));
}

void
ButtonPanel::AddKey(unsigned key_code) noexcept
{
  assert(!buttons.empty());
  assert(keys[buttons.size() - 1] == 0);

  keys[buttons.size() - 1] = key_code;
}

inline unsigned
ButtonPanel::Width(unsigned i) const noexcept
{
  return std::max(buttons[i]->GetMinimumWidth(),
                  Layout::GetMinimumControlHeight());
}

unsigned
ButtonPanel::RangeMaxWidth(unsigned start, unsigned end) const noexcept
{
  unsigned max_width = Layout::Scale(50);
  for (unsigned i = start; i < end; ++i) {
    unsigned width = Width(i);
    if (width > max_width)
      max_width = width;
  }

  return max_width;
}

PixelRect
ButtonPanel::VerticalRange(PixelRect rc, unsigned start, unsigned end) noexcept
{
  const unsigned n = end - start;
  assert(n > 0);

  const unsigned width = RangeMaxWidth(start, end);
  const int margin = (int)ButtonFrameRenderer::GetEdgeMargin(rc);

  /* the column keeps its width; the two extra margins become the gap
     towards the edge of the dialog and towards the widget next to it,
     which is the gap the buttons have between each other */
  auto column_rc = rc.CutLeftSafe(width + 2 * margin);
  column_rc.Grow(-margin);

  const unsigned total_height = column_rc.GetHeight();
  const unsigned max_height = n * Layout::GetMaximumControlHeight();
  /* Cap the stack so landscape left bars stay control-sized; only the
     few leftover pixels from used_height / n go to the last button. */
  const unsigned used_height = std::min(total_height, max_height);

  /* Proportional tops/bottoms keep every rect non-inverted even when
     used_height < n (integer division would otherwise overrun). */
  for (unsigned i = start; i < end; ++i) {
    const unsigned idx = i - start;
    PixelRect button_rc = column_rc;
    button_rc.top = column_rc.top + (int)(used_height * idx / n);
    button_rc.bottom = column_rc.top + (int)(used_height * (idx + 1) / n);
    if (button_rc.bottom <= button_rc.top)
      button_rc.bottom = button_rc.top + 1;

    buttons[i]->Move(button_rc);
  }

  return rc;
}

PixelRect
ButtonPanel::HorizontalRange(PixelRect rc,
                             unsigned start, unsigned end) noexcept
{
  const unsigned n = end - start;
  assert(n > 0);

  const unsigned total_height = rc.GetHeight();
  const unsigned max_row_height = Layout::GetMaximumControlHeight();
  const unsigned row_height = std::max(1u,
    max_row_height < total_height / 2
      ? max_row_height
      : std::max(Layout::GetMinimumControlHeight(),
                 total_height / 2));
  auto row_rc = rc.CutBottomSafe(row_height);

  /* the buttons keep the gap to the dialog edges that they have
     between each other; the row is measured, not the shrinking
     remainder, so every row gets the same inset */
  row_rc.Grow(-(int)ButtonFrameRenderer::GetEdgeMargin(row_rc), 0);

  const unsigned total_width = row_rc.GetWidth();

  /* Proportional left/right absorbs the total_width % n remainder into
     later buttons (no empty strip) and avoids inverted rects. */
  for (unsigned i = start; i < end; ++i) {
    const unsigned idx = i - start;
    PixelRect button_rc = row_rc;
    button_rc.left = row_rc.left + (int)(total_width * idx / n);
    button_rc.right = row_rc.left + (int)(total_width * (idx + 1) / n);
    if (button_rc.right <= button_rc.left)
      button_rc.right = button_rc.left + 1;

    buttons[i]->Move(button_rc);
  }

  return rc;
}

PixelRect
ButtonPanel::LeftLayout(PixelRect rc) noexcept
{
  if (buttons.empty())
    return rc;

  return VerticalRange(rc, 0, buttons.size());
}

PixelRect
ButtonPanel::LeftLayout() noexcept
{
  return LeftLayout(parent.GetClientRect());
}

inline unsigned
ButtonPanel::FitButtonRow(unsigned start, unsigned total_width) const noexcept
{
  const unsigned n_buttons = buttons.size();
  unsigned max_width = Width(start);
  unsigned i = start + 1;
  for (; i < n_buttons; ++i) {
    /* determine max_width incrementally */
    unsigned width = Width(i);
    if (width > max_width)
      max_width = width;

    /* would adding that button fit into the row? */
    if ((i - start + 1) * max_width > total_width)
      /* no, doesn't fit - omit it and break this loop */
      break;
  }

  return i;
}

void
ButtonPanel::CollectBottomRows(StaticArray<BottomRow, MAX_BUTTONS> &rows,
                               unsigned total_width) const noexcept
{
  rows.clear();

  const unsigned n_buttons = buttons.size();
  if (n_buttons == 0)
    return;

  /* naive button distribution algorithm: distribute as many buttons
     as possible into each row; weakness: the last row may have only
     one button */

  for (unsigned i = 0; i < n_buttons;) {
    unsigned end = FitButtonRow(i, total_width);
    assert(end > i);

    auto &row = rows.append();
    row.start = i;
    row.end = i = end;
  }

  /* optimise the naive result: try to move buttons down until we see
     no further chance for improvement */

  bool modified;
  do {
    modified = false;

    for (unsigned i = rows.size() - 1; i > 0; --i) {
      auto &dest_row = rows[i];
      auto &src_row = rows[i - 1];

      /* the upper row has many more buttons than the lower row */
      if (dest_row.size() + 2 <= src_row.size()) {
        unsigned max_width = RangeMaxWidth(dest_row.start - 1,
                                           dest_row.end);
        unsigned row_width = (dest_row.size() + 1) * max_width;

        /* yes, we can move one button down */
        if (row_width <= total_width) {
          --src_row.end;
          --dest_row.start;
          modified = true;
        }
      }
    }
  } while (modified);
}

unsigned
ButtonPanel::BottomRowCount(unsigned total_width) const noexcept
{
  StaticArray<BottomRow, MAX_BUTTONS> rows;
  CollectBottomRows(rows, total_width);
  return rows.size();
}

PixelRect
ButtonPanel::BottomLayout(PixelRect rc) noexcept
{
  if (buttons.empty())
    return rc;

  const unsigned margin = ButtonFrameRenderer::GetEdgeMargin(rc);

  /* leave the same gap below the bottom row as between two rows */
  rc.CutBottomSafe(margin);

  /* what a row has left once both dialog edges have got their gap */
  const unsigned total_width = rc.GetWidth() - 2 * margin;

  StaticArray<BottomRow, MAX_BUTTONS> rows;
  CollectBottomRows(rows, total_width);
  assert(!rows.empty());

  for (int i = rows.size() - 1; i >= 0; --i) {
    const auto &row = rows[i];

    rc = HorizontalRange(rc, row.start, row.end);
  }

  /* and the same gap above the top row, towards the widget */
  rc.CutBottomSafe(margin);

  return rc;
}

PixelRect
ButtonPanel::BottomLayout() noexcept
{
  return BottomLayout(parent.GetClientRect());
}

void
ButtonPanel::ReselectToFirstEnabled() noexcept
{
  if (selected_index < 0)
    return;

  const auto is_usable = [this](unsigned i) {
    return buttons[i]->IsVisible() && buttons[i]->IsEnabled();
  };

  if (selected_index < (int)buttons.size() &&
      is_usable((unsigned)selected_index)) {
    /* Keep or restore the highlight if it was cleared while this
       action was briefly disabled. */
    buttons[selected_index]->SetSelected(true);
    return;
  }

  for (unsigned i = 0; i < buttons.size(); ++i) {
    if (is_usable(i)) {
      if (selected_index < (int)buttons.size() && selected_index >= 0)
        buttons[selected_index]->SetSelected(false);
      selected_index = (int)i;
      buttons[selected_index]->SetSelected(true);
      return;
    }
  }
}

void
ButtonPanel::OnButtonGainedFocus(Button &b) noexcept
{
  if (selected_index < 0)
    return;

  unsigned i;
  for (i = 0; i < buttons.size(); ++i) {
    if (buttons[i] == &b)
      break;
  }
  if (i >= buttons.size() || (int)i == selected_index)
    return;

  if (selected_index >= 0 && (unsigned)selected_index < buttons.size())
    buttons[selected_index]->SetSelected(false);

  selected_index = (int)i;
  b.SetSelected(true);
}

void
ButtonPanel::ShowAll() noexcept
{
  for (auto i : buttons)
    i->Show();
}

void
ButtonPanel::HideAll() noexcept
{
  for (auto i : buttons)
    i->Hide();
}

void
ButtonPanel::Raise() noexcept
{
  for (auto i : buttons)
    i->BringToTop();
}

bool
ButtonPanel::HasFocus() const noexcept
{
  return std::any_of(buttons.begin(), buttons.end(), [](const Button *b){
    return b->HasFocus();
  });
}

bool
ButtonPanel::MoveFocus(bool forward) noexcept
{
  const int n = buttons.size();

  int i = forward ? -1 : n;
  for (int j = 0; j < n; ++j)
    if (buttons[j]->HasFocus())
      i = j;

  const int step = forward ? 1 : -1;
  for (i += step; i >= 0 && i < n; i += step) {
    Button &button = *buttons[i];
    if (button.IsVisible() && button.IsEnabled()) {
      button.SetFocus();
      return true;
    }
  }

  return false;
}

void
ButtonPanel::SetSelectedIndex(unsigned _index) noexcept
{
  assert(selected_index >= 0);
  assert(_index < buttons.size());

  if (_index == (unsigned)selected_index)
    return;

  buttons[selected_index]->SetSelected(false);
  selected_index = _index;
  buttons[selected_index]->SetSelected(true);
}

bool
ButtonPanel::SelectPrevious() noexcept
{
  for (int i = selected_index - 1; i >= 0; --i) {
    const auto &button = *buttons[i];
    if (button.IsVisible() && button.IsEnabled()) {
      SetSelectedIndex(i);
      return true;
    }
  }

  return false;
}

bool
ButtonPanel::SelectNext() noexcept
{
  for (unsigned i = selected_index + 1, n = buttons.size();
       i < n; ++i) {
    const auto &button = *buttons[i];
    if (button.IsVisible() && button.IsEnabled()) {
      SetSelectedIndex(i);
      return true;
    }
  }

  return false;
}

bool
ButtonPanel::KeyPress(unsigned key_code) noexcept
{
  assert(key_code != 0);

  const unsigned n = buttons.size();
  for (unsigned i = 0; i < n; ++i) {
    if (keys[i] == key_code) {
      buttons[i]->Click();
      return true;
    }
  }

  if (selected_index >= 0) {
    if (key_code == KEY_LEFT) {
      SelectPrevious();
      return true;
    } else if (key_code == KEY_RIGHT) {
      SelectNext();
      return true;
    } else if (key_code == KEY_RETURN) {
      if (Button *button = GetSelectedButton()) {
        button->Click();
        return true;
      }
    }
  }

  return false;
}
