// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Form/Form.hpp"
#include "Form/ButtonPanel.hpp"
#include "Widget/ManagedWidget.hpp"

#include <memory>
#include <type_traits>
class Widget;
class GroupedListWidget;

class WidgetDialog : public WndForm {
protected:
  ButtonPanel buttons;
  ManagedWidget widget;

private:
  bool full;
  bool auto_size;
  bool changed = false;

  /** FitToList() is on the stack */
  bool fitting = false;

  /**
   * Set by the floating-list code, which the debug tools do not
   * link.  Null leaves a fitted dialog where it is.
   */
  static void (*layout_refit)(WidgetDialog &dialog,
                              const PixelRect &rc);

  static void RefitLayout(WidgetDialog &dialog,
                          const PixelRect &rc) noexcept;

  /**
   * Client width asked for by FitToList().  Zero means this dialog
   * is not sized to a list.
   */
  unsigned fit_client_width = 0;

protected:
  // Expose auto_size to derived classes
  bool IsAutoSize() const noexcept {
    return auto_size;
  }

public:
  explicit WidgetDialog(const DialogLook &look);

  WidgetDialog(UI::SingleWindow &parent, const DialogLook &look,
               const PixelRect &rc, const char *caption,
               Widget *widget) noexcept;

  struct Auto {};

  /**
   * Create a dialog, but do not associate it with a #Widget yet.
   * Call FinishPreliminary() to resume building the dialog.
   */
  WidgetDialog(Auto, UI::SingleWindow &parent, const DialogLook &look,
               const char *caption) noexcept;

  /**
   * Create a dialog with an automatic size (by
   * Widget::GetMinimumSize() and Widget::GetMaximumSize()).
   */
  WidgetDialog(Auto, UI::SingleWindow &parent, const DialogLook &look,
               const char *caption, Widget *widget) noexcept;

  struct Full {};

  /**
   * Create a dialog, but do not associate it with a #Widget yet.
   * Call FinishPreliminary() to resume building the dialog.
   */
  WidgetDialog(Full, UI::SingleWindow &parent, const DialogLook &look,
               const char *caption) noexcept;

  /**
   * Create a full-screen dialog.
   */
  WidgetDialog(Full, UI::SingleWindow &parent, const DialogLook &look,
               const char *caption, Widget *widget) noexcept;

  struct Floating {};

  /**
   * A short grouped list, centred, with the buttons under the list.
   * The width comes from the rows, once they have a value.
   */
  WidgetDialog(Floating, UI::SingleWindow &parent, const DialogLook &look,
               const char *caption, GroupedListWidget *list) noexcept;

  virtual ~WidgetDialog();

  const ButtonLook &GetButtonLook() const {
    return buttons.GetLook();
  }

  void FinishPreliminary(Widget *widget);
  void FinishPreliminary(std::unique_ptr<Widget> widget) noexcept;

  bool GetChanged() const {
    return changed;
  }

  /**
   * Place the button strip and return the rectangle left for the
   * widget.  A short dialog can keep the strip along the bottom
   * when the client is wider than it is tall.
   */
  virtual PixelRect LayoutButtons() noexcept;

  /**
   * Size this dialog to a short grouped list and keep it centred on
   * #parent_rc.  The buttons stay under the list.  A later layout
   * change repeats this fit.
   *
   * @param preferred_client_width the width the list asks for,
   * before the frame and the shadow
   */
  void FitToList(const PixelRect &parent_rc,
                 unsigned preferred_client_width) noexcept;

  /**
   * Fit again to the width of the rows.  A short explanation is
   * included.  A longer one scrolls inside the list.
   */
  void RefitList() noexcept;

  /**
   * Cursor keys, the button bar, and a refit while the explanation
   * opens.  Call it after the buttons have been added.
   */
  void PrepareFloatingList() noexcept;

  /**
   * Ensure that the widget is prepared.
   */
  void PrepareWidget() {
    widget.Prepare();
  }

  Widget &GetWidget() {
    assert(widget.IsDefined());
    return *widget.Get();
  }

  Widget *StealWidget() {
    assert(widget.IsDefined());
    widget.Unprepare();
    return widget.Steal();
  }

  Button *AddButton(std::unique_ptr<ButtonRenderer> &&renderer,
                    Button::Callback callback) noexcept {
    return buttons.Add(std::move(renderer), std::move(callback));
  }

  Button *
  AddButton(const char *caption,
            Button::Callback callback,
            SymbolRenderer::Icon icon = SymbolRenderer::Icon::NONE) noexcept
  {
    return buttons.Add(caption, std::move(callback), icon);
  }

  Button *AddButton(const char *caption, int modal_result) {
    return AddButton(caption, MakeModalResultCallback(modal_result));
  }

  Button *AddSymbolButton(const char *caption,
                          Button::Callback callback) noexcept {
    return buttons.AddSymbol(caption, std::move(callback));
  }

  Button *AddSymbolButton(SymbolRenderer::Icon icon,
                          Button::Callback callback) noexcept
  {
    return buttons.AddSymbol(icon, std::move(callback));
  }

  void AddButtonKey(unsigned key_code) {
    return buttons.AddKey(key_code);
  }

  /**
   * The buttons of this dialog, e.g. for
   * GroupedListWidget::SetActionBar().
   */
  ButtonPanel &GetButtonPanel() noexcept {
    return buttons;
  }

  /**
   * @see ButtonPanel::EnableCursorSelection()
   */
  void EnableCursorSelection(unsigned _index=0) {
    buttons.EnableCursorSelection(_index);
  }

  void ResyncButtonPanelSelection() noexcept {
    buttons.ReselectToFirstEnabled();
  }

  int ShowModal();

  /* virtual methods from class WndForm */
  void SetModalResult(int id) noexcept override;

protected:
  void AutoSize();
  void AutoSize(const PixelRect &parent_rc);

protected:
  /* virtual methods from class Window */
  void OnDestroy() noexcept override;
  void OnResize(PixelSize new_size) noexcept override;

  /* virtual methods from class WndForm */
  void ReinitialiseLayout(const PixelRect &rc) noexcept override;
  void SetDefaultFocus() noexcept override;
  bool OnAnyKeyDown(unsigned key_code) noexcept override;
};

/**
 * Helper class for #WidgetDialog which can construct a #Widget of the
 * given type.
 */
template<typename T>
class TWidgetDialog final : public WidgetDialog {
  static_assert(std::is_base_of_v<Widget, T>, "Not a Widget");

public:
  using WidgetDialog::WidgetDialog;

  template<typename... Args>
  void SetWidget(Args&&... args) {
    FinishPreliminary(std::make_unique<T>(std::forward<Args>(args)...));
  }

  auto &GetWidget() noexcept {
    return static_cast<T &>(WidgetDialog::GetWidget());
  }
};

/**
 * Show a #Widget in a dialog, with OK and Cancel buttons.
 *
 * @param widget the #Widget to be displayed; it is not "prepared" and
 * will be "unprepared" (but "initialised") before returning; the
 * caller is responsible for destructing it
 * @return true if changed data was saved
 */
bool
DefaultWidgetDialog(UI::SingleWindow &parent, const DialogLook &look,
                    const char *caption, const PixelRect &rc, Widget &widget);

bool
DefaultWidgetDialog(UI::SingleWindow &parent, const DialogLook &look,
                    const char *caption, Widget &widget);
