// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "AudioConfigPanel.hpp"
#include "Audio/Features.hpp"

#ifdef HAVE_PCM_PLAYER

#include "Audio/Sound.hpp"
#include "Audio/VarioGlue.hpp"
#include "Audio/VarioSettings.hpp"
#include "Monitor/TrafficMonitor.hpp"
#include "ui/event/Timer.hpp"
#include "Form/DataField/Boolean.hpp"
#include "Form/DataField/Enum.hpp"
#include "Form/DataField/Float.hpp"
#include "Form/DataField/Listener.hpp"
#include "Formatter/UserUnits.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "Profile/Keys.hpp"
#include "UIGlobals.hpp"
#include "Units/Units.hpp"
#include "Widget/RowFormWidget.hpp"

#ifdef HAVE_VOLUME_CONTROLLER
#include "Audio/VolumeController.hpp"
#endif

enum ControlIndex {
#ifdef HAVE_VOLUME_CONTROLLER
  MASTER_VOLUME,
  MASTER_VOLUME_SPACER,
#endif
  ENABLED,
  SPOKEN_CLIMB_RATE,
  VOICE_VOLUME,
  VOICE_TEST,
  WARNING_VOLUME,
  WARNING_TEST,
  VOLUME,
  VARIO_TEST,
  SWITCHING_MODE,
  DEAD_BAND_ENABLED,
  SPACER,
  MIN_FREQUENCY,
  ZERO_FREQUENCY,
  MAX_FREQUENCY,
  SPACER2,
  DEAD_BAND_MIN,
  DEAD_BAND_MAX,
};

static constexpr StaticEnumChoice switching_modes[] = {
  { VarioSoundSwitchingMode::MANUAL, NC_("Setting", "Manual") },
  { VarioSoundSwitchingMode::AUTO, NC_("Setting", "Auto") },
  nullptr
};

class AudioConfigPanel final
  : public RowFormWidget, DataFieldListener {
  bool vario_previewing = false;

  void EndVarioPreview() noexcept;
  UI::Timer vario_preview_timer{[this]() { EndVarioPreview(); }};

  void WithSliderVolumes() noexcept;
  void TestVoice() noexcept;
  void TestWarning() noexcept;
  void TestVario() noexcept;

public:
  AudioConfigPanel()
    :RowFormWidget(UIGlobals::GetDialogLook()) {}

  void ShowAudioVarioControls(bool show) noexcept;
  void ShowDeadBandThresholds(bool show) noexcept;

  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;
  void Hide() noexcept override;
  bool Save(bool &changed) noexcept override;

private:
  void OnModified(DataField &df) noexcept override;
};

void
AudioConfigPanel::EndVarioPreview() noexcept
{
  vario_preview_timer.Cancel();
  if (!vario_previewing)
    return;

  vario_previewing = false;
  AudioVarioGlue::EndPreview();
  AudioVarioGlue::Configure(CommonInterface::GetUISettings().sound.vario);
}

void
AudioConfigPanel::WithSliderVolumes() noexcept
{
  SetVolumes(static_cast<unsigned>(GetValueInteger(VOICE_VOLUME)),
             static_cast<unsigned>(GetValueInteger(WARNING_VOLUME)));
}

void
AudioConfigPanel::TestVoice() noexcept
{
  const auto saved = CommonInterface::GetUISettings().sound;
  WithSliderVolumes();
  PlaySpokenAlertExample();
  SetVolumes(saved.voice_volume, saved.warning_volume);
}

void
AudioConfigPanel::TestWarning() noexcept
{
  const auto saved = CommonInterface::GetUISettings().sound;
  WithSliderVolumes();
  PlayResource("IDR_WAV_BEEPBWEEP");
  SetVolumes(saved.voice_volume, saved.warning_volume);
}

void
AudioConfigPanel::TestVario() noexcept
{
  EndVarioPreview();
  AudioVarioGlue::BeginPreview(
      static_cast<unsigned>(GetValueInteger(VOLUME)));
  vario_previewing = true;
  vario_preview_timer.Schedule(std::chrono::seconds{2});
}

void
AudioConfigPanel::Hide() noexcept
{
  EndVarioPreview();
  RowFormWidget::Hide();
}

void
AudioConfigPanel::ShowAudioVarioControls(bool show) noexcept
{
  SetRowAvailable(VOLUME, show);
  SetRowAvailable(VARIO_TEST, show);
  SetRowAvailable(SWITCHING_MODE, show);
  SetRowAvailable(DEAD_BAND_ENABLED, show);
  SetRowAvailable(SPACER, show);
  SetRowAvailable(MIN_FREQUENCY, show);
  SetRowAvailable(ZERO_FREQUENCY, show);
  SetRowAvailable(MAX_FREQUENCY, show);
}

void
AudioConfigPanel::ShowDeadBandThresholds(bool show) noexcept
{
  SetRowAvailable(SPACER2, show);
  SetRowAvailable(DEAD_BAND_MIN, show);
  SetRowAvailable(DEAD_BAND_MAX, show);
}

void
AudioConfigPanel::OnModified(DataField &df) noexcept
{
  if (IsDataField(ENABLED, df)) {
    const DataFieldBoolean &enabled = (const DataFieldBoolean &)df;
    ShowAudioVarioControls(enabled.GetValue());
    const DataFieldBoolean &dead_band =
      (const DataFieldBoolean &)GetDataField(DEAD_BAND_ENABLED);
    ShowDeadBandThresholds(enabled.GetValue() && dead_band.GetValue());
  } else if (IsDataField(DEAD_BAND_ENABLED, df)) {
    const DataFieldBoolean &dead_band = (const DataFieldBoolean &)df;
    const DataFieldBoolean &enabled =
      (const DataFieldBoolean &)GetDataField(ENABLED);
    ShowDeadBandThresholds(enabled.GetValue() && dead_band.GetValue());
  }
}

void
AudioConfigPanel::Prepare(ContainerWindow &parent,
                          const PixelRect &rc) noexcept
{
  RowFormWidget::Prepare(parent, rc);

  const auto &sound = CommonInterface::GetUISettings().sound;

#ifdef HAVE_VOLUME_CONTROLLER
  AddInteger(_("Master Volume"),
             _("The overall audio output volume."),
             "%d %%", "%d",
             0, VolumeController::GetMaxValue(), 1, sound.master_volume);

  AddSpacer();
#endif

  const bool have_audio_vario = AudioVarioGlue::HaveAudioVario();
  const auto &settings = CommonInterface::GetUISettings().sound.vario;

  if (have_audio_vario)
    AddBoolean(_("Audio Vario"),
               _("Emulate the sound of an electronic vario."),
               settings.enabled, this);
  else
    /* the spoken climb rate does not need the audio vario */
    AddDummy();

  AddBoolean(_("Spoken climb rate"),
             _("While circling, speak the average climb of the last 30 "
               "seconds every 30 seconds: \"one point five\"."),
             sound.spoken_climb_rate);

  AddInteger(_("Voice Volume"),
             _("Volume of spoken alerts."),
             "%u %%", "%u",
             0, 100, 1, sound.voice_volume);
  AddButton(_("Test spoken alert"), [this]() { TestVoice(); });
  AddInteger(_("Warning Volume"),
             _("Volume of short beeps."),
             "%u %%", "%u",
             0, 100, 1, sound.warning_volume);
  AddButton(_("Test warning"), [this]() { TestWarning(); });

  if (!have_audio_vario)
    return;

  AddInteger(_("Vario Volume"),
             _("The audio vario sound volume."), "%u %%", "%u",
             0, 100, 1, settings.volume);
  AddButton(_("Test vario"), [this]() { TestVario(); });

  AddEnum(C_("Setting", "Mode switching"),
      _("Choose whether the audio vario stays in manual mode or switches automatically between Vario in circling and STF in cruise. Manual mode starts in Vario after each restart and can be changed by external input events. In the built-in simulator, STF audio needs valid airspeed and total-energy vario input; without those, manual STF is silent and auto cruise falls back to vario."),
          switching_modes, (unsigned)settings.switching_mode);

  AddBoolean(_("Enable Deadband"),
             _("Mute the audio output in when the current lift is in a "
               "certain range around zero"), settings.dead_band_enabled,
             this);

  AddSpacer();
  SetExpertRow(SPACER);

  AddInteger(_("Min. Frequency"),
             _("The tone frequency that is played at maximum sink rate."),
             "%u Hz", "%u",
             50, 3000, 50, settings.min_frequency);
  SetExpertRow(MIN_FREQUENCY);

  AddInteger(_("Zero Frequency"),
             _("The tone frequency that is played at zero climb rate."),
             "%u Hz", "%u",
             50, 3000, 50, settings.zero_frequency);
  SetExpertRow(ZERO_FREQUENCY);

  AddInteger(_("Max. Frequency"),
             _("The tone frequency that is played at maximum climb rate."),
             "%u Hz", "%u",
             50, 3000, 50, settings.max_frequency);
  SetExpertRow(MAX_FREQUENCY);

  AddSpacer();
  SetExpertRow(SPACER2);

  AddFloat(_("Deadband min. lift"),
           _("Below this lift threshold the vario will start to play sounds if the 'Deadband' feature is enabled."),
           "%.1f %s", "%.1f",
           Units::ToUserVSpeed(-5), 0,
           GetUserVerticalSpeedStep(), false, UnitGroup::VERTICAL_SPEED,
           settings.min_dead);
  SetExpertRow(DEAD_BAND_MIN);
  DataFieldFloat &db_min = (DataFieldFloat &)GetDataField(DEAD_BAND_MIN);
  db_min.SetFormat(GetUserVerticalSpeedFormat(false, true));

  AddFloat(_("Deadband max. lift"),
           _("Above this lift threshold the vario will start to play sounds if the 'Deadband' feature is enabled."),
           "%.1f %s", "%.1f",
           0, Units::ToUserVSpeed(2),
           GetUserVerticalSpeedStep(), false, UnitGroup::VERTICAL_SPEED,
           settings.max_dead);
  SetExpertRow(DEAD_BAND_MAX);
  DataFieldFloat &db_max = (DataFieldFloat &)GetDataField(DEAD_BAND_MAX);
  db_max.SetFormat(GetUserVerticalSpeedFormat(false, true));

  ShowAudioVarioControls(settings.enabled);
  ShowDeadBandThresholds(settings.enabled && settings.dead_band_enabled);
}

bool
AudioConfigPanel::Save(bool &changed) noexcept
{
  auto &sound = CommonInterface::SetUISettings().sound;

#ifdef HAVE_VOLUME_CONTROLLER
  changed |= SaveValueInteger(MASTER_VOLUME, ProfileKeys::MasterAudioVolume,
                              sound.master_volume);
#endif

  changed |= SaveValue(SPOKEN_CLIMB_RATE, ProfileKeys::SpokenClimbRate,
                       sound.spoken_climb_rate);

  changed |= SaveValueInteger(VOICE_VOLUME, ProfileKeys::SoundVoiceVolume,
                              sound.voice_volume);
  changed |= SaveValueInteger(WARNING_VOLUME,
                              ProfileKeys::SoundWarningVolume,
                              sound.warning_volume);

  if (!AudioVarioGlue::HaveAudioVario())
    return true;

  auto &settings = CommonInterface::SetUISettings().sound.vario;

  changed |= SaveValue(ENABLED, ProfileKeys::SoundAudioVario,
                       settings.enabled);

  changed |= SaveValueInteger(VOLUME, ProfileKeys::SoundVolume,
                              settings.volume);

  changed |= SaveValueEnum(SWITCHING_MODE, ProfileKeys::VarioSoundSwitchingMode,
                           settings.switching_mode);

  changed |= SaveValue(DEAD_BAND_ENABLED, ProfileKeys::VarioDeadBandEnabled,
                       settings.dead_band_enabled);

  changed |= SaveValueInteger(MIN_FREQUENCY, ProfileKeys::VarioMinFrequency,
                              settings.min_frequency);

  changed |= SaveValueInteger(ZERO_FREQUENCY, ProfileKeys::VarioZeroFrequency,
                              settings.zero_frequency);

  changed |= SaveValueInteger(MAX_FREQUENCY, ProfileKeys::VarioMaxFrequency,
                              settings.max_frequency);

  changed |= SaveValue(DEAD_BAND_MIN, UnitGroup::VERTICAL_SPEED,
                       ProfileKeys::VarioDeadBandMin, settings.min_dead);

  changed |= SaveValue(DEAD_BAND_MAX, UnitGroup::VERTICAL_SPEED,
                       ProfileKeys::VarioDeadBandMax, settings.max_dead);

  return true;
}

std::unique_ptr<Widget>
CreateAudioConfigPanel()
{
  return std::make_unique<AudioConfigPanel>();
}

#endif /* HAVE_PCM_PLAYER */
