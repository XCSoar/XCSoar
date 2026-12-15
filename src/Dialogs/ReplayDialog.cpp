// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ReplayDialog.hpp"

#include "BackendComponents.hpp"
#include "Components.hpp"
#include "Dialogs/DataManagement/ExportFlightsPanel.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/JobDialog.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/NumberEntry.hpp"
#include "Dialogs/WidgetDialog.hpp"
#include "Dialogs/PickList.hpp"
#include "Widget/GroupedListWidget.hpp"
#include "Look/DialogLook.hpp"
#include "UIGlobals.hpp"
#include "Interface.hpp"
#include "Replay/Replay.hpp"
#include "Language/Language.hpp"
#include "NMEA/CirclingInfo.hpp"
#include "Renderer/SymbolButtonRenderer.hpp"
#include "ui/event/PeriodicTimer.hpp"
#include "util/StaticString.hxx"

#include <algorithm>
#include <chrono>

namespace {

/**
 * Replay as one group.  Flight opens the log list.  An empty choice
 * is the demo.  Rate is written as soon as a value is chosen.
 * Start/Stop and the jumps through the recording stay dialog buttons.
 *
 * The dialog floats over the map, sized to this list, and is fitted
 * again when the list or the screen layout changes.
 */
class ReplaySetup final {
  using ValueState = GroupedListWidget::ValueState;
  GroupedListWidget *list = nullptr;
  WidgetDialog *dialog = nullptr;
  Replay &replay;
  Button *play_stop_button = nullptr;
  Button *seek_buttons[4]{};
  bool showing_stop = false;

  /** where "Seek" jumps to, in minutes since the recording started */
  unsigned flight_minutes = 0;

  /** nullptr until a log is chosen; empty runs the demo */
  AllocatedPath path;

public:
  explicit ReplaySetup(Replay &_replay) noexcept
    :replay(_replay), path(replay.GetFilename()) {}

  void SetList(GroupedListWidget &_list) noexcept {
    list = &_list;
  }

  void SetDialog(WidgetDialog &_dialog) noexcept {
    dialog = &_dialog;
  }

  void Refresh() noexcept;
  void CreateButtons() noexcept;

  /** Follow the replay, which can also stop at the end of the log. */
  void UpdateButtons() noexcept;

private:
  void Build() noexcept;
  void EditFlight();
  void EditRate();
  void EditFlightMinutes();

  void OnPlayStopClicked() noexcept;

  /**
   * Jump within the running replay, with a progress bar.
   *
   * @param seek called with the threads and the job runner; returns
   * false if the jump was not possible
   * @param error the message shown in that case
   */
  template<typename F>
  void Seek(F &&seek, const char *error) noexcept;

  [[nodiscard]]
  const char *FlightValue() const noexcept;

};

static void
FormatReplayRate(double value, StaticString<64> &text)
{
  text.Format("%.0f x", value);
}

const char *
ReplaySetup::FlightValue() const noexcept
{
  if (path == nullptr || path.empty())
    return _("Demo");

  return path.GetBase().c_str();
}

void
ReplaySetup::Build() noexcept
{
  list->AddGroup(nullptr);

  list->AddValue(_("Flight"),
                 _("Name of file to replay. May be an IGC file (.igc) "
                   "or a raw NMEA log file (.nmea). "
                   "Leave blank to run the demo."),
                 [this](ValueState &state) {
                   state.text = FlightValue();
                 },
                 [this]{ EditFlight(); });

  list->AddValue(_("Rate"),
                 _("Time acceleration of replay. Set to 0 for pause, "
                   "1 for normal real-time replay."),
                 [this](ValueState &state) {
                   StaticString<64> text;
                   FormatReplayRate(replay.GetTimeScale(), text);
                   state.text = text.c_str();
                 },
                 [this]{ EditRate(); });

  list->AddValue(_("Flight min"),
                 _("Position in the flight to jump to, in minutes since the "
                   "recording started."),
                 [this](ValueState &state) {
                   StaticString<16> text;
                   text.Format("%u", flight_minutes);
                   state.text = text.c_str();
                 },
                 [this]{ EditFlightMinutes(); });
}

void
ReplaySetup::Refresh() noexcept
{
  if (list->GetItemCount() == 0)
    Build();

  if (list->UpdateValues() && dialog != nullptr)
    dialog->RefitList();
}

void
ReplaySetup::CreateButtons() noexcept
{
  play_stop_button = dialog->AddSymbolButton(
    SymbolRenderer::Icon::PLAY, [this]{ OnPlayStopClicked(); });

  seek_buttons[0] = dialog->AddButton(_("+10'"), [this]{
    /* reaching the end of the recording succeeds, so only a rejected
       seek (demo mode, or no fix read yet) is reported */
    Seek([this](auto &merge, auto &calculation, auto &runner){
      return replay.SeekForward(std::chrono::minutes{10},
                                merge, calculation, runner);
    }, _("Could not seek replay."));
  });

  seek_buttons[1] = dialog->AddButton(_("Seek"), [this]{
    Seek([this](auto &merge, auto &calculation, auto &runner){
      return replay.SeekToFlightElapsedMinutes(flight_minutes, merge,
                                               calculation, runner);
    }, _("Could not seek replay."));
  });

  seek_buttons[2] = dialog->AddButton(_("Circling"), [this]{
    Seek([this](auto &merge, auto &calculation, auto &runner){
      return replay.SeekToNextFlightMode(CirclingMode::CLIMB, merge,
                                         calculation, runner);
    }, _("No further circling phase found."));
  });

  seek_buttons[3] = dialog->AddButton(_("Cruise"), [this]{
    Seek([this](auto &merge, auto &calculation, auto &runner){
      return replay.SeekToNextFlightMode(CirclingMode::CRUISE, merge,
                                         calculation, runner);
    }, _("No further cruise phase found."));
  });

  UpdateButtons();
}

void
ReplaySetup::UpdateButtons() noexcept
{
  const bool active = replay.IsActive();
  if (showing_stop != active) {
    showing_stop = active;
    auto &renderer =
      static_cast<SymbolButtonRenderer &>(play_stop_button->GetRenderer());
    renderer.SetIcon(active ? SymbolRenderer::Icon::STOP
                            : SymbolRenderer::Icon::PLAY);
    play_stop_button->Invalidate();
  }

  for (auto *button : seek_buttons)
    button->SetEnabled(active);
}

void
ReplaySetup::OnPlayStopClicked() noexcept
{
  if (showing_stop) {
    replay.Stop();
  } else if (!replay.IsActive()) {
    const Path start_path = path == nullptr || path.empty()
      ? Path{""}
      : Path{path};

    try {
      replay.Start(start_path,
                   CommonInterface::GetSystemSettings().devices[0]);
    } catch (...) {
      ShowError(std::current_exception(), _("Replay"));
    }
  }

  UpdateButtons();
}

template<typename F>
void
ReplaySetup::Seek(F &&seek, const char *error) noexcept
{
  if (backend_components == nullptr ||
      backend_components->merge_thread == nullptr ||
      backend_components->calculation_thread == nullptr)
    return;

  if (!replay.IsActive()) {
    ShowMessageBox(_("Replay is not active."), _("Replay"), MB_OK);
    return;
  }

  DialogJobRunner runner{UIGlobals::GetMainWindow(),
                         UIGlobals::GetDialogLook(),
                         _("Replay"), true};

  if (!seek(*backend_components->merge_thread,
            *backend_components->calculation_thread, runner))
    ShowMessageBox(error, _("Replay"), MB_OK);
}

void
ReplaySetup::EditFlight()
{
  AllocatedPath chosen = path == nullptr
    ? nullptr
    : AllocatedPath(Path(path));
  switch (PickReplayFlight(_("Flight"), chosen)) {
  case ReplayFlightChoice::CANCEL:
    return;

  case ReplayFlightChoice::DEMO:
    path = nullptr;
    break;

  case ReplayFlightChoice::FILE:
    path = std::move(chosen);
    break;
  }

  Refresh();
}

void
ReplaySetup::EditRate()
{
  double value = replay.GetTimeScale();
  if (!PickList(_("Rate"), value, 0, 10, 1, FormatReplayRate))
    return;

  replay.SetTimeScale(value);
  Refresh();
}

void
ReplaySetup::EditFlightMinutes()
{
  if (!NumberEntryDialog(_("Flight min"), flight_minutes, 4))
    return;

  flight_minutes = std::min(flight_minutes, Replay::MAX_SEEK_MINUTES);
  Refresh();
}

} // namespace

void
ShowReplayDialog(Replay &replay) noexcept
{
  const DialogLook &look = UIGlobals::GetDialogLook();
  auto *list = new GroupedListWidget(look);
  ReplaySetup setup(replay);
  setup.SetList(*list);

  WidgetDialog dialog(WidgetDialog::Floating{}, UIGlobals::GetMainWindow(),
                      look, _("Replay"), list);
  setup.SetDialog(dialog);
  setup.CreateButtons();
  dialog.AddButton(_("Close"), mrOK);

  dialog.PrepareFloatingList();
  setup.Refresh();

  /* Playback can stop at the end of the recording while this is open. */
  UI::PeriodicTimer update_timer{[&setup]{ setup.UpdateButtons(); }};
  update_timer.Schedule(std::chrono::milliseconds{250});

  dialog.ShowModal();
}
