// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ReplayDialog.hpp"

#include "BackendComponents.hpp"
#include "Components.hpp"
#include "Dialogs/DataManagement/ExportFlightsPanel.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/JobDialog.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/WidgetDialog.hpp"
#include "Form/DataField/Base.hpp"
#include "Form/DataField/File.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "NMEA/CirclingInfo.hpp"
#include "Renderer/SymbolButtonRenderer.hpp"
#include "Replay/Replay.hpp"
#include "Repository/FileType.hpp"
#include "UIGlobals.hpp"
#include "Widget/RowFormWidget.hpp"
#include "ui/event/PeriodicTimer.hpp"

class ReplayControlWidget final
  : public RowFormWidget
{
  enum Controls {
    FILE,
    RATE,
    FLIGHT_MINUTES,
  };

  Replay &replay;
  Button *play_stop_button = nullptr;
  Button *seek_buttons[4]{};
  bool showing_stop = false;

public:
  ReplayControlWidget(Replay &_replay, const DialogLook &look) noexcept
    :RowFormWidget(look), replay(_replay) {}

  void CreateButtons(WidgetDialog &dialog) noexcept {
    play_stop_button = dialog.AddSymbolButton(
      SymbolRenderer::Icon::PLAY, [this]() { OnPlayStopClicked(); });
    seek_buttons[0] =
      dialog.AddButton(_("+10'"), [this](){ OnSkipClicked(); });
    seek_buttons[1] =
      dialog.AddButton(_("Seek"), [this](){ OnSeekClicked(); });
    seek_buttons[2] = dialog.AddButton(
        _("Circling"), [this](){ OnSeekNextCirclingClicked(); });
    seek_buttons[3] =
      dialog.AddButton(_("Cruise"), [this](){ OnSeekNextCruiseClicked(); });
    UpdateButtons();
  }

  void UpdateButtons() noexcept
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

private:
  void OnPlayStopClicked() noexcept;
  void OnSkipClicked() noexcept;
  void OnSeekClicked() noexcept;
  void OnSeekNextCirclingClicked() noexcept;
  void OnSeekNextCruiseClicked() noexcept;

  static bool EditReplayFile(const char *caption, DataField &df,
                             const char *help_text);

public:
  /* virtual methods from class Widget */
  void Prepare(ContainerWindow &parent,
               const PixelRect &rc) noexcept override;
};

void
ReplayControlWidget::Prepare([[maybe_unused]] ContainerWindow &parent,
                             [[maybe_unused]] const PixelRect &rc) noexcept
{
  WndProperty &file = *AddFile(_("Flight"),
          _("Name of file to replay. May be an IGC file (.igc) or a raw NMEA log file (.nmea). Leave blank to run the demo."),
          {},
          {FileType::NMEA, FileType::IGC},
          true);
  file.SetEditCallback(EditReplayFile);
  LoadValue(FILE, replay.GetFilename());
  GetFileDataField(FILE).Sort(FileDataField::SortOrder::DESCENDING, true);

  AddFloat(_("Rate"),
           _("Time acceleration of replay. Set to 0 for pause, 1 for normal real-time replay."),
           "%.0f x", "%.0f",
           0, 10, 1, false, replay.GetTimeScale());
  GetDataField(RATE).SetOnModified([this]{
    replay.SetTimeScale(GetValueFloat(RATE));
  });

  AddInteger(_("Flight min"),
             _("Position in the flight to jump to, in minutes since the "
               "recording started."),
             "%u", "%u",
             0, Replay::MAX_SEEK_MINUTES, 1, 0);
}

inline void
ReplayControlWidget::OnPlayStopClicked() noexcept
{
  if (showing_stop) {
    replay.Stop();
  } else if (!replay.IsActive()) {
    try {
      replay.Start(GetValueFile(FILE),
                   CommonInterface::GetSystemSettings().devices[0]);
    } catch (...) {
      ShowError(std::current_exception(), _("Replay"));
    }
  }

  UpdateButtons();
}

inline void
ReplayControlWidget::OnSkipClicked() noexcept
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

  /* reaching the end of the recording succeeds, so only a rejected
     seek (demo mode, or no fix read yet) is reported */
  if (!replay.SeekForward(std::chrono::minutes{10},
                          *backend_components->merge_thread,
                          *backend_components->calculation_thread, runner))
    ShowMessageBox(_("Could not seek replay."), _("Replay"), MB_OK);
}

bool
ReplayControlWidget::EditReplayFile([[maybe_unused]] const char *caption,
                                    DataField &df,
                                    [[maybe_unused]] const char *help_text)
{
  auto &file = static_cast<FileDataField &>(df);
  AllocatedPath path(file.GetValue());
  switch (PickReplayFlight(_("Flight"), path)) {
  case ReplayFlightChoice::CANCEL:
    return false;

  case ReplayFlightChoice::DEMO:
    file.SetIndex(0);
    return true;

  case ReplayFlightChoice::FILE:
    file.ForceModify(path);
    return true;
  }

  return false;
}

inline void
ReplayControlWidget::OnSeekClicked() noexcept
{
  if (backend_components == nullptr ||
      backend_components->merge_thread == nullptr ||
      backend_components->calculation_thread == nullptr)
    return;

  if (!replay.IsActive()) {
    ShowMessageBox(_("Replay is not active."), _("Replay"), MB_OK);
    return;
  }

  const unsigned minutes =
    static_cast<unsigned>(GetValueInteger(FLIGHT_MINUTES));

  DialogJobRunner runner{UIGlobals::GetMainWindow(),
                         UIGlobals::GetDialogLook(),
                         _("Replay"), true};

  if (!replay.SeekToFlightElapsedMinutes(
        minutes, *backend_components->merge_thread,
        *backend_components->calculation_thread, runner))
    ShowMessageBox(_("Could not seek replay."), _("Replay"), MB_OK);
}

inline void
ReplayControlWidget::OnSeekNextCirclingClicked() noexcept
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

  if (!replay.SeekToNextFlightMode(
        CirclingMode::CLIMB, *backend_components->merge_thread,
        *backend_components->calculation_thread, runner))
    ShowMessageBox(_("No further circling phase found."), _("Replay"),
                   MB_OK);
}

inline void
ReplayControlWidget::OnSeekNextCruiseClicked() noexcept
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

  if (!replay.SeekToNextFlightMode(
        CirclingMode::CRUISE, *backend_components->merge_thread,
        *backend_components->calculation_thread, runner))
    ShowMessageBox(_("No further cruise phase found."), _("Replay"),
                   MB_OK);
}

void
ShowReplayDialog(Replay &replay) noexcept
{
  const DialogLook &look = UIGlobals::GetDialogLook();
  ReplayControlWidget *widget = new ReplayControlWidget(replay, look);
  WidgetDialog dialog(WidgetDialog::Auto{}, UIGlobals::GetMainWindow(),
                      look, _("Replay"), widget);
  widget->CreateButtons(dialog);
  dialog.AddButton(_("Close"), mrOK);

  /* Playback can stop at the end of the recording while this is open. */
  UI::PeriodicTimer update_timer{[widget] { widget->UpdateButtons(); }};
  update_timer.Schedule(std::chrono::milliseconds{250});
  dialog.ShowModal();
}
