// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "AirspaceWarningDialog.hpp"
#include "Airspace.hpp"
#include "Dialogs/WidgetDialog.hpp"
#include "Form/Button.hpp"
#include "Look/DialogLook.hpp"
#include "Look/MapLook.hpp"
#include "Renderer/AirspaceWarningStatusRenderer.hpp"
#include "Formatter/UserUnits.hpp"
#include "Renderer/TwoTextRowsRenderer.hpp"
#include "ui/canvas/Canvas.hpp"
#include "Screen/Layout.hpp"
#include "ui/event/KeyCode.hpp"
#include "ui/event/KeyRepeat.hpp"
#include "ui/event/PeriodicTimer.hpp"
#include "Airspace/AirspaceWarning.hpp"
#include "Airspace/ProtectedAirspaceWarningManager.hpp"
#include "Airspace/AirspaceWarningManager.hpp"
#include "Formatter/AirspaceFormatter.hpp"
#include "Renderer/AirspacePreviewRenderer.hpp"
#include "Engine/Airspace/AbstractAirspace.hpp"
#include "util/Macros.hpp"
#include "Interface.hpp"
#include "ActionInterface.hpp"
#include "Language/Language.hpp"
#include "Asset.hpp"
#include "Look/Colors.hpp"
#include "Widget/ListWidget.hpp"
#include "UIGlobals.hpp"
#include "LogFile.hpp"
#include "util/StringFormat.hpp"
#include <Message.hpp>

#include <algorithm>
#include <cassert>
#include <exception>
#include <vector>

#include <stdio.h>

bool
IsAirspaceClearanceAllowed(AirspaceClass type) noexcept
{
  return CommonInterface::GetComputerSettings().airspace.warnings
    .IsClassClearanceAllowed(type);
}

bool
TrySetAirspaceClearance(ProtectedAirspaceWarningManager &manager,
                        ConstAirspacePtr airspace,
                        bool set) noexcept
{
  try {
    manager.SetCleared(std::move(airspace), set);
    return true;
  } catch (const std::exception &e) {
    LogFmt("Failed to update airspace clearance: {}", e.what());
    Message::AddMessage(_("Failed to update airspace clearance"));
    return false;
  } catch (...) {
    LogError(std::current_exception(),
             "Failed to update airspace clearance");
    Message::AddMessage(_("Failed to update airspace clearance"));
    return false;
  }
}

class AirspaceWarningListWidget final
  : public ListWidget {

  ProtectedAirspaceWarningManager &airspace_warnings;

  /**
   * Non-owning: only valid for the #ShowModal scope after
   * #CreateButtons.
   */
  WidgetDialog *self_dialog{nullptr};

  UI::PeriodicTimer update_list_timer{[this]{ UpdateList(); }};

  Button *ack_button;
  Button *ack_day_button;
  Button *enable_button;
  Button *clearance_button;
  Button *revoke_clearance_button;
  Button *radio_button;
  Button *details_button;

  std::vector<AirspaceWarning> warning_list;

  /**
   * Current list cursor airspace.
   */
  ConstAirspacePtr selected_airspace;

  /**
   * Was #selected_airspace alerting because the aircraft is inside?
   */
  bool selected_inside = false;

  TwoTextRowsRenderer row_renderer;

public:
  AirspaceWarningListWidget(ProtectedAirspaceWarningManager &aw)
    :airspace_warnings(aw)
  {}

  void CreateButtons(WidgetDialog &dialog) {
    self_dialog = &dialog;
    ack_button = dialog.AddButton(_("ACK"), [this](){ Ack(); });
    ack_day_button = dialog.AddButton(_("Ack Day"), [this](){ AckDay(); });
    enable_button = dialog.AddButton(_("Enable"), [this](){ Enable(); });
    clearance_button = dialog.AddButton(_("Clearance"),
                                         [this](){ ChangeClearance(true); });
    revoke_clearance_button = dialog.AddButton(_("Revoke Clearance"),
                                         [this](){ ChangeClearance(false); });
    radio_button = dialog.AddButton(_("Radio"), [this](){ Radio(); });
    details_button = dialog.AddButton(_("Details"), [this](){ Details(); });
  }

  void CopyList();

  /**
   * Show the current warnings.
   *
   * @return false if the selected warning was replaced or became more
   * urgent; an action chosen before must not be applied then
   */
  bool UpdateList();

  /**
   * If the pilot has just answered the selected warning, select the
   * most urgent one which is still open.  ACK is not highlighted: the
   * next KEY_RETURN must not acknowledge a warning the pilot has not
   * read.
   */
  void SelectOpenWarning() noexcept;

  void UpdateButtons();

  /**
   * Return to the list row and its default action, dropping any other
   * selected action.
   *
   * @param highlight highlight ACK, so the next KEY_RETURN presses it;
   * if false, then that KEY_RETURN only highlights ACK
   */
  void ResetAction(bool highlight) noexcept;

  /**
   * If the selected action has been disabled, go back to ACK.  ACK
   * itself stays selected while it is disabled: KEY_RETURN then does
   * nothing.  It must never press another button instead, least of
   * all Ack Day.
   */
  void DropUnavailableAction() noexcept;

  [[gnu::pure]]
  const AbstractAirspace *GetSelectedAirspace() const;

  [[gnu::pure]]
  bool HasWarning() const;

  void Ack();
  void AckDay();
  void Enable();
  void ChangeClearance(bool set);
  void Radio() noexcept;
  void Details() noexcept;

  /* virtual methods from Widget */
  bool KeyPress(unsigned key_code) noexcept override;
  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;
  void Show(const PixelRect &rc) noexcept override;
  void Hide() noexcept override;

  /* virtual methods from ListItemRenderer */
  void OnPaintItem(Canvas &canvas, const PixelRect rc,
                   unsigned idx) noexcept override;

  /* virtual methods from ListCursorHandler */
  void OnCursorMoved(unsigned index) noexcept override;

  bool CanActivateItem([[maybe_unused]] unsigned index) const noexcept override {
    return true;
  }

  void OnActivateItem(unsigned index) noexcept override;
};

static WndForm *dialog = NULL;
static AirspaceWarningListWidget *list;

/**
 * Opened by the #AirspaceWarningMonitor and not by the pilot.
 */
static bool automatic;


const AbstractAirspace *
AirspaceWarningListWidget::GetSelectedAirspace() const
{
  return selected_airspace.get();
}

void
AirspaceWarningListWidget::UpdateButtons()
{
  auto &airspace = selected_airspace;
  if (airspace == NULL) {
    ack_button->SetEnabled(false);
    ack_day_button->SetEnabled(false);
    enable_button->SetEnabled(false);
    clearance_button->SetEnabled(false);
    revoke_clearance_button->SetEnabled(false);
    radio_button->SetEnabled(false);
    details_button->SetEnabled(false);
    DropUnavailableAction();
    return;
  }

  ProtectedAirspaceWarningManager::ExclusiveLease lease(airspace_warnings);
  const AirspaceWarning *warning = lease->GetWarningPtr(*airspace);
  if (warning == nullptr) {
    ack_button->SetEnabled(false);
    ack_day_button->SetEnabled(false);
    enable_button->SetEnabled(false);
    clearance_button->SetEnabled(false);
    revoke_clearance_button->SetEnabled(false);
    radio_button->SetEnabled(airspace->GetRadioFrequency().IsDefined());
    details_button->SetEnabled(true);
    DropUnavailableAction();
    return;
  }

  const bool cleared = warning->IsCleared();

  ack_button->SetEnabled(warning->IsAckExpired());
  ack_day_button->SetEnabled(!warning->GetAckDay());
  enable_button->SetEnabled(!warning->IsAckExpired());
  clearance_button->SetEnabled(
    !cleared &&
    IsAirspaceClearanceAllowed(airspace->GetTypeOrClass()));
  revoke_clearance_button->SetEnabled(cleared);
  radio_button->SetEnabled(airspace->GetRadioFrequency().IsDefined());
  details_button->SetEnabled(true);

  DropUnavailableAction();
}

void
AirspaceWarningListWidget::ResetAction(bool highlight) noexcept
{
  auto &panel = self_dialog->GetButtonPanel();
  if (panel.HasFocus())
    GetList().SetFocus();

  panel.DisableCursorSelection();
  if (highlight)
    panel.EnableCursorSelection();
}

void
AirspaceWarningListWidget::DropUnavailableAction() noexcept
{
  auto &panel = self_dialog->GetButtonPanel();
  if (panel.GetSelectedButton() == nullptr &&
      (panel.GetSelectedIndex() > 0 || panel.HasFocus()))
    ResetAction(panel.GetSelectedIndex() >= 0);
}

void
AirspaceWarningListWidget::Prepare(ContainerWindow &parent,
                                   const PixelRect &rc) noexcept
{
  const auto &look = UIGlobals::GetDialogLook();

  CreateList(parent, look, rc,
             row_renderer.CalculateLayout(*look.list.font, *look.list.font));
}

bool
AirspaceWarningListWidget::KeyPress(unsigned key_code) noexcept
{
  if (!GetList().HasFocus()) {
    if (key_code == KEY_UP) {
      ResetAction(true);
      return true;
    }

    return key_code == KEY_RETURN && UI::IsKeyRepeat();
  }

  auto &panel = self_dialog->GetButtonPanel();

  switch (key_code) {
  case KEY_UP:
  case KEY_DOWN:
    /* stop at both ends: an acknowledged warning moves to the end of
       the list, and leaving it there would lead to Ack Day */
    ListWidget::KeyPress(key_code);
    return true;

  case KEY_LEFT:
  case KEY_RIGHT:
  case KEY_RETURN:
    /* a held key must not answer a warning */
    if (key_code == KEY_RETURN && UI::IsKeyRepeat())
      return true;

    if (panel.GetSelectedIndex() < 0) {
      ResetAction(true);
      return true;
    }

    /* the list would open the details if ACK is disabled */
    return key_code == KEY_RETURN && panel.GetSelectedButton() == nullptr;

  default:
    return false;
  }
}

void
AirspaceWarningListWidget::OnCursorMoved(unsigned i) noexcept
{
  auto airspace = i < warning_list.size()
    ? warning_list[i].GetAirspacePtr()
    : nullptr;
  selected_inside = airspace != nullptr &&
    warning_list[i].IsInside() && warning_list[i].IsActive();

  if (airspace != selected_airspace) {
    /* an action chosen for one warning must not apply to another */
    selected_airspace = std::move(airspace);
    ResetAction(self_dialog->GetButtonPanel().GetSelectedIndex() >= 0);
  }

  UpdateButtons();
}

void
AirspaceWarningListWidget::Show(const PixelRect &rc) noexcept
{
  ListWidget::Show(rc);
  UpdateList();
  ResetAction(!automatic);
  update_list_timer.Schedule(std::chrono::milliseconds(500));
}

void
AirspaceWarningListWidget::Hide() noexcept
{
  update_list_timer.Cancel();
  ListWidget::Hide();
}

void
AirspaceWarningListWidget::OnActivateItem([[maybe_unused]] unsigned i) noexcept
{
  Details();
}

bool
AirspaceWarningListWidget::HasWarning() const
{
  ProtectedAirspaceWarningManager::Lease lease(airspace_warnings);
  return std::any_of(lease->begin(), lease->end(),
                     [](const auto &i){ return i.IsActive(); });
}

static void
Hide()
{
  dialog->Hide();
  dialog->SetModalResult(mrOK);
}

static void
AutoHide()
{
  // Close an automatically opened dialog if no warning exists
  if (!list->HasWarning() && automatic)
    Hide();
}

void
AirspaceWarningListWidget::Ack()
{
  /* the list on the screen may be older than the warning */
  if (!UpdateList())
    return;

  const auto &airspace = selected_airspace;
  if (airspace != NULL) {
    airspace_warnings.Acknowledge(airspace);
    UpdateList();
    SelectOpenWarning();
    AutoHide();
  }
}

void
AirspaceWarningListWidget::AckDay()
{
  if (!UpdateList())
    return;

  const auto &airspace = selected_airspace;
  if (airspace != NULL) {
    try {
      airspace_warnings.AcknowledgeDay(airspace, true);
    } catch (const std::exception &e) {
      LogFmt("Failed to acknowledge airspace warning for day: {}",
             e.what());
      Message::AddMessage(_("Failed to acknowledge airspace warning for day"));
      return;
    } catch (...) {
      LogError(std::current_exception(),
               "Failed to acknowledge airspace warning for day");
      Message::AddMessage(_("Failed to acknowledge airspace warning for day"));
      return;
    }

    UpdateList();
    SelectOpenWarning();
    AutoHide();
  }
}

void
AirspaceWarningListWidget::ChangeClearance(bool set)
{
  if (!UpdateList() || selected_airspace == nullptr)
    return;
  if (!TrySetAirspaceClearance(airspace_warnings, selected_airspace, set))
    return;

  UpdateList();
  SelectOpenWarning();
}

void
AirspaceWarningListWidget::Enable()
{
  const auto &airspace = selected_airspace;
  if (airspace == NULL)
    return;

  try {
    airspace_warnings.AcknowledgeDay(airspace, false);
    airspace_warnings.AcknowledgeInside(airspace, false);
    airspace_warnings.AcknowledgeWarning(airspace, false);
  } catch (const std::exception &e) {
    LogFmt("Failed to re-enable airspace warning: {}", e.what());
    Message::AddMessage(_("Failed to re-enable airspace warning"));
    return;
  } catch (...) {
    LogError(std::current_exception(),
             "Failed to re-enable airspace warning");
    Message::AddMessage(_("Failed to re-enable airspace warning"));
    return;
  }

  UpdateList();
}

void
AirspaceWarningListWidget::Radio() noexcept
{
  if (selected_airspace == nullptr)
    return;

  const auto freq = selected_airspace->GetRadioFrequency();
  if (!freq.IsDefined())
    return;

  const char *name = selected_airspace->GetName();
  ActionInterface::SetActiveFrequency(freq,
                                      name != nullptr && *name != '\0'
                                      ? name
                                      : nullptr);
}

void
AirspaceWarningListWidget::Details() noexcept
{
  if (selected_airspace == nullptr)
    return;

  try {
    dlgAirspaceDetails(selected_airspace, &airspace_warnings);
  } catch (...) {
    LogError(std::current_exception(), "Failed to open airspace details");
    Message::AddMessage(_("Failed to open airspace details"));
  }
}

void
AirspaceWarningListWidget::OnPaintItem(Canvas &canvas,
                                       const PixelRect paint_rc,
                                       unsigned i) noexcept
{
  char buffer[128];

  // This constant defines the margin that should be respected
  // for renderring within the paint_rc area.
  const unsigned padding = Layout::GetTextPadding();

  if (i == 0 && warning_list.empty()) {
    /* the warnings were emptied between the opening of the dialog and
       this refresh, so only need to display "No Warnings" for top
       item, otherwise exit immediately */
    row_renderer.DrawFirstRow(canvas, paint_rc, _("No Warnings"));
    return;
  }

  assert(i < warning_list.size());

  const auto &warning = warning_list[i];
  const AbstractAirspace &airspace = warning.GetAirspace();

  PixelRect layout_rc = paint_rc;
  const unsigned line_height = paint_rc.GetHeight();
  {
    const AirspaceLook &airspace_look = UIGlobals::GetMapLook().airspace;
    const AirspaceRendererSettings &airspace_renderer =
      CommonInterface::GetMapSettings().airspace;

    const PixelPoint pt(layout_rc.left + line_height / 2,
                        layout_rc.top + line_height / 2);
    const unsigned radius = line_height / 2 - padding;
    AirspacePreviewRenderer::Draw(canvas, airspace, pt, radius,
                                  airspace_renderer, airspace_look);
    layout_rc.left += line_height + padding;
  }

  const Font &list_font = *UIGlobals::GetDialogLook().list.font;
  const int status_width = AirspaceWarningStatusWidth(list_font);
  // "1888" is used in order to have enough space for 4-digit heights with "AGL"
  const int altitude_width = canvas.CalcTextWidth("1888 m AGL");

  // Dynamic columns scaling - "name" column is flexible, altitude and state
  // columns are fixed-width.
  auto [text_altitude_rc, status_rc] =
    layout_rc.VerticalSplit(layout_rc.right - status_width);
  auto text_rc =
    text_altitude_rc.VerticalSplit(text_altitude_rc.right - (padding + altitude_width)).first;
  text_rc.right -= padding;

  if (warning.IsCleared() || warning.IsCoveredByClearance()) {
    if (!IsDithered())
      canvas.SetTextColor(AirspaceClearanceTextColor(
        UIGlobals::GetDialogLook().dark_mode, canvas.GetTextColor()));
  } else if (!warning.IsActive())
    canvas.SetTextColor(COLOR_GRAY);

  { // name, altitude info
    StringFormat(buffer, ARRAY_SIZE(buffer), "%s %s", airspace.GetName(),
                 AirspaceFormatter::GetClassOrType(airspace));

    row_renderer.DrawFirstRow(canvas, text_rc, buffer);

    AirspaceFormatter::FormatAltitudeShort(buffer, airspace.GetTop());
    row_renderer.DrawRightFirstRow(canvas, text_altitude_rc, buffer);

    AirspaceFormatter::FormatAltitudeShort(buffer, airspace.GetBase());
    row_renderer.DrawRightSecondRow(canvas, text_altitude_rc, buffer);
  }

  if (const auto &solution = warning.GetSolution();
      warning.IsWarning() && !warning.IsInside() && solution.IsValid()) {
    StringFormat(buffer, ARRAY_SIZE(buffer), _("%d secs"),
                 (int)solution.elapsed_time.count());

    if (solution.distance > 0) {
      const size_t len = strlen(buffer);
      StringFormat(buffer + len, ARRAY_SIZE(buffer) - len,
                   _(" dist %d m"), (int)solution.distance);
    } else {
      /* the airspace is right above or below us - show the vertical
         distance */
      const size_t len = strlen(buffer);
      StringFormat(buffer + len, ARRAY_SIZE(buffer) - len,
                   "%s", _(" vertical "));

      const size_t len2 = strlen(buffer);
      auto delta = solution.altitude - CommonInterface::Basic().nav_altitude;
      char relative_altitude[ARRAY_SIZE(buffer)];
      FormatRelativeUserAltitude(delta, relative_altitude, true);
      StringFormat(buffer + len2, ARRAY_SIZE(buffer) - len2,
                   "%s", relative_altitude);
    }

    row_renderer.DrawSecondRow(canvas, text_rc, buffer);
  }

  DrawAirspaceWarningStatus(canvas, list_font, status_rc,
                            AirspaceWarningStatusFrom(warning));
}

inline void
AirspaceWarningListWidget::CopyList()
{
  const ProtectedAirspaceWarningManager::Lease lease(airspace_warnings);
  warning_list = {lease->begin(), lease->end()};
}

bool
AirspaceWarningListWidget::UpdateList()
{
  CopyList();

  const auto old_airspace = selected_airspace;
  const bool old_inside = selected_inside;

  /* this may move the cursor to another airspace */
  GetList().SetLength(std::max<std::size_t>(warning_list.size(), 1));

  if (const auto it = std::find_if(warning_list.begin(), warning_list.end(),
                                   [&old_airspace](const auto &i){
                                     return i.GetAirspacePtr() == old_airspace;
                                   });
      it != warning_list.end())
    GetList().SetCursorIndex(std::distance(warning_list.begin(), it));

  OnCursorMoved(GetList().GetCursorIndex());

  const bool changed = selected_airspace != old_airspace ||
    (selected_inside && !old_inside);
  if (changed) {
    /* the warning was replaced or became more urgent without the
       pilot's doing */
    ResetAction(false);

    /* a finger may be holding one of these buttons; disabling cancels
       that */
    for (Button *button : {ack_button, ack_day_button, enable_button,
                           clearance_button, revoke_clearance_button})
      button->SetEnabled(false);
    UpdateButtons();
  }

  GetList().Invalidate();
  AutoHide();
  return !changed;
}

void
AirspaceWarningListWidget::SelectOpenWarning() noexcept
{
  const unsigned i = GetList().GetCursorIndex();
  if (i < warning_list.size() && warning_list[i].IsActive())
    return;

  const auto it = std::find_if(warning_list.begin(), warning_list.end(),
                               [](const auto &w){ return w.IsActive(); });
  if (it == warning_list.end())
    return;

  GetList().SetCursorIndex(std::distance(warning_list.begin(), it));
  ResetAction(false);
}

bool
dlgAirspaceWarningVisible()
{
  return (dialog != NULL);
}

void
dlgAirspaceWarningsShowModal(ProtectedAirspaceWarningManager &_warnings,
                             bool _automatic)
{
  if (dlgAirspaceWarningVisible())
    return;

  automatic = _automatic;

  list = new AirspaceWarningListWidget(_warnings);

  WidgetDialog dialog2(WidgetDialog::Full{}, UIGlobals::GetMainWindow(),
                       UIGlobals::GetDialogLook(),
                       _("Airspace Warnings"), list);
  list->CreateButtons(dialog2);
  dialog2.AddButton(_("Close"), mrOK);

  dialog = &dialog2;

  dialog2.ShowModal();

  // Needed for dlgAirspaceWarningVisible()
  dialog = NULL;
}
