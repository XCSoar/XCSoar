// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "LiveTrack24ConfigPanel.hpp"
#include "TrackingIntervalChoices.hpp"
#include "Profile/Keys.hpp"
#include "Form/Edit.hpp"
#include "Form/DataField/Boolean.hpp"
#include "Form/DataField/Enum.hpp"
#include "Form/DataField/Listener.hpp"
#include "Language/Language.hpp"
#include "Tracking/Features.hpp"
#include "Tracking/TrackingSettings.hpp"
#include "Widget/RowFormWidget.hpp"
#include "Interface.hpp"
#include "UIGlobals.hpp"

#ifdef HAVE_LIVETRACK24

enum ControlIndex {
  LT24_ENABLED,
  LT24_INVERVAL,
  LT24_VEHICLE_TYPE,
  LT24_VEHICLE_NAME,
  LT24_USERNAME,
  LT24_PASSWORD,
  LT24_PRIVACY,
  LT24_ASK_STATUS,
};

static constexpr StaticEnumChoice vehicle_type_list[] = {
  { LiveTrack24::Settings::VehicleType::GLIDER, N_("Glider") },
  { LiveTrack24::Settings::VehicleType::PARAGLIDER, N_("Paraglider") },
  { LiveTrack24::Settings::VehicleType::POWERED_AIRCRAFT, N_("Powered aircraft") },
  { LiveTrack24::Settings::VehicleType::HOT_AIR_BALLOON, N_("Hot-air balloon") },
  { LiveTrack24::Settings::VehicleType::HANGGLIDER_FLEX, N_("Hangglider (Flex/FAI1)") },
  { LiveTrack24::Settings::VehicleType::HANGGLIDER_RIGID, N_("Hangglider (Rigid/FAI5)") },
  nullptr,
};

static constexpr StaticEnumChoice privacy_list[] = {
  { LiveTrack24::Settings::Privacy::PUBLIC, N_("Public"),
    N_("Everybody can see the track.") },
  { LiveTrack24::Settings::Privacy::FRIENDS, N_("Friends only"),
    N_("Only your LiveTrack24 friends can see the track.") },
  { LiveTrack24::Settings::Privacy::PRIVATE, N_("Private"),
    N_("Only you can see the track.") },
  nullptr,
};

class LiveTrack24ConfigPanel final
  : public RowFormWidget, DataFieldListener {
public:
  LiveTrack24ConfigPanel()
    :RowFormWidget(UIGlobals::GetDialogLook()) {}

  void SetEnabled(bool enabled);

  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;
  bool Save(bool &changed) noexcept override;

private:
  void OnModified(DataField &df) noexcept override;
};

void
LiveTrack24ConfigPanel::SetEnabled(bool enabled)
{
  SetRowEnabled(LT24_INVERVAL, enabled);
  SetRowEnabled(LT24_VEHICLE_TYPE, enabled);
  SetRowEnabled(LT24_VEHICLE_NAME, enabled);
  SetRowEnabled(LT24_USERNAME, enabled);
  SetRowEnabled(LT24_PASSWORD, enabled);
  SetRowEnabled(LT24_PRIVACY, enabled);
  SetRowEnabled(LT24_ASK_STATUS, enabled);
}

void
LiveTrack24ConfigPanel::OnModified(DataField &df) noexcept
{
  if (IsDataField(LT24_ENABLED, df)) {
    const DataFieldBoolean &dfb = (const DataFieldBoolean &)df;
    SetEnabled(dfb.GetValue());
  }
}

void
LiveTrack24ConfigPanel::Prepare(ContainerWindow &parent,
                                const PixelRect &rc) noexcept
{
  const TrackingSettings &settings =
    CommonInterface::GetComputerSettings().tracking;

  RowFormWidget::Prepare(parent, rc);

  AddBoolean(_("Enable"), "", settings.livetrack24.enabled, this);

  AddTrackingIntervalRow(*this, settings.livetrack24.interval);

  AddEnum(_("Vehicle Type"), _("Type of vehicle used."), vehicle_type_list,
          (unsigned)settings.livetrack24.vehicleType);
  AddText(_("Vehicle Name"), _("Name of vehicle used."),
          settings.livetrack24.vehicle_name);

  AddText(_("Username"),
          _("Your LiveTrack24 account.  Without an account, no position "
            "is sent."),
          settings.livetrack24.username);
  AddPassword(_("Password"), "", settings.livetrack24.password);

  AddEnum(_("Privacy"), _("Who can see your track on LiveTrack24."),
          privacy_list, (unsigned)settings.livetrack24.privacy);

  AddBoolean(_("Ask for the end-of-flight status"),
             _("After landing, ask how the flight ended and report the "
               "answer to LiveTrack24 (as the LiveTracker24 trackers do "
               "with their buttons).  When disabled, \"Everything OK\" "
               "is reported without asking."),
             settings.livetrack24.ask_status);

  SetEnabled(settings.livetrack24.enabled);
}

bool
LiveTrack24ConfigPanel::Save(bool &_changed) noexcept
{
  bool changed = false;

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;

  changed |= SaveValue(LT24_ENABLED, ProfileKeys::LiveTrack24Enabled,
                       settings.livetrack24.enabled);

  changed |= SaveValueEnum(LT24_INVERVAL,
                           ProfileKeys::LiveTrack24TrackingInterval,
                           settings.livetrack24.interval);

  changed |= SaveValueEnum(LT24_VEHICLE_TYPE,
                           ProfileKeys::LiveTrack24TrackingVehicleType,
                           settings.livetrack24.vehicleType);

  changed |= SaveValue(LT24_VEHICLE_NAME,
                       ProfileKeys::LiveTrack24TrackingVehicleName,
                       settings.livetrack24.vehicle_name);

  changed |= SaveValue(LT24_USERNAME, ProfileKeys::LiveTrack24Username,
                       settings.livetrack24.username);

  changed |= SaveValue(LT24_PASSWORD, ProfileKeys::LiveTrack24Password,
                       settings.livetrack24.password);

  changed |= SaveValueEnum(LT24_PRIVACY, ProfileKeys::LiveTrack24Privacy,
                           settings.livetrack24.privacy);

  changed |= SaveValue(LT24_ASK_STATUS, ProfileKeys::LiveTrack24AskStatus,
                       settings.livetrack24.ask_status);

  _changed |= changed;
  return true;
}

#endif /* HAVE_LIVETRACK24 */

std::unique_ptr<Widget>
CreateLiveTrack24ConfigPanel()
{
#ifdef HAVE_LIVETRACK24
  return std::make_unique<LiveTrack24ConfigPanel>();
#else
  return nullptr;
#endif
}
