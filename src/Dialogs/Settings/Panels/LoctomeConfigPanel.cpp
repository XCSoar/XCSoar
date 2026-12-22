// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "LoctomeConfigPanel.hpp"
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

#ifdef HAVE_LOCTOME

enum ControlIndex {
  LOC_ENABLED,
  LOC_INVERVAL,
  LOC_VEHICLE_TYPE,
  LOC_VEHICLE_NAME,
  LOC_USERNAME,
  LOC_PASSWORD,
  LOC_PRIVACY,
  LOC_ASK_STATUS,
};

static constexpr StaticEnumChoice vehicle_type_list[] = {
  { Loctome::Settings::VehicleType::GLIDER, N_("Glider") },
  { Loctome::Settings::VehicleType::PARAGLIDER, N_("Paraglider") },
  { Loctome::Settings::VehicleType::POWERED_AIRCRAFT, N_("Powered aircraft") },
  { Loctome::Settings::VehicleType::HOT_AIR_BALLOON, N_("Hot-air balloon") },
  { Loctome::Settings::VehicleType::HANGGLIDER_FLEX, N_("Hangglider (Flex/FAI1)") },
  { Loctome::Settings::VehicleType::HANGGLIDER_RIGID, N_("Hangglider (Rigid/FAI5)") },
  nullptr,
};

static constexpr StaticEnumChoice privacy_list[] = {
  { Loctome::Settings::Privacy::PUBLIC, N_("Public"),
    N_("Everybody can see the track.") },
  { Loctome::Settings::Privacy::FRIENDS, N_("Friends only"),
    N_("Only your Loctome friends can see the track.") },
  { Loctome::Settings::Privacy::PRIVATE, N_("Private"),
    N_("Only you can see the track.") },
  nullptr,
};

class LoctomeConfigPanel final
  : public RowFormWidget, DataFieldListener {
public:
  LoctomeConfigPanel()
    :RowFormWidget(UIGlobals::GetDialogLook()) {}

  void SetEnabled(bool enabled);

  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;
  bool Save(bool &changed) noexcept override;

private:
  void OnModified(DataField &df) noexcept override;
};

void
LoctomeConfigPanel::SetEnabled(bool enabled)
{
  SetRowEnabled(LOC_INVERVAL, enabled);
  SetRowEnabled(LOC_VEHICLE_TYPE, enabled);
  SetRowEnabled(LOC_VEHICLE_NAME, enabled);
  SetRowEnabled(LOC_USERNAME, enabled);
  SetRowEnabled(LOC_PASSWORD, enabled);
  SetRowEnabled(LOC_PRIVACY, enabled);
  SetRowEnabled(LOC_ASK_STATUS, enabled);
}

void
LoctomeConfigPanel::OnModified(DataField &df) noexcept
{
  if (IsDataField(LOC_ENABLED, df)) {
    const DataFieldBoolean &dfb = (const DataFieldBoolean &)df;
    SetEnabled(dfb.GetValue());
  }
}

void
LoctomeConfigPanel::Prepare(ContainerWindow &parent,
                                const PixelRect &rc) noexcept
{
  const TrackingSettings &settings =
    CommonInterface::GetComputerSettings().tracking;

  RowFormWidget::Prepare(parent, rc);

  AddBoolean(_("Enable"), "", settings.loctome.enabled, this);

  AddTrackingIntervalRow(*this, settings.loctome.interval);

  AddEnum(_("Vehicle Type"), _("Type of vehicle used."), vehicle_type_list,
          (unsigned)settings.loctome.vehicleType);
  AddText(_("Vehicle Name"), _("Name of vehicle used."),
          settings.loctome.vehicle_name);

  AddText(_("Username"),
          _("Your Loctome account.  Without an account, no position "
            "is sent."),
          settings.loctome.username);
  AddPassword(_("Password"), "", settings.loctome.password);

  AddEnum(_("Privacy"), _("Who can see your track on Loctome."),
          privacy_list, (unsigned)settings.loctome.privacy);

  AddBoolean(_("Ask for the end-of-flight status"),
             _("After landing, ask how the flight ended and report the "
               "answer to Loctome.  When disabled, \"Everything OK\" "
               "is reported without asking."),
             settings.loctome.ask_status);

  SetEnabled(settings.loctome.enabled);
}

bool
LoctomeConfigPanel::Save(bool &_changed) noexcept
{
  bool changed = false;

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;

  changed |= SaveValue(LOC_ENABLED, ProfileKeys::LoctomeEnabled,
                       settings.loctome.enabled);

  changed |= SaveValueEnum(LOC_INVERVAL,
                           ProfileKeys::LoctomeTrackingInterval,
                           settings.loctome.interval);

  changed |= SaveValueEnum(LOC_VEHICLE_TYPE,
                           ProfileKeys::LoctomeTrackingVehicleType,
                           settings.loctome.vehicleType);

  changed |= SaveValue(LOC_VEHICLE_NAME,
                       ProfileKeys::LoctomeTrackingVehicleName,
                       settings.loctome.vehicle_name);

  changed |= SaveValue(LOC_USERNAME, ProfileKeys::LoctomeUsername,
                       settings.loctome.username);

  changed |= SaveValue(LOC_PASSWORD, ProfileKeys::LoctomePassword,
                       settings.loctome.password);

  changed |= SaveValueEnum(LOC_PRIVACY, ProfileKeys::LoctomePrivacy,
                           settings.loctome.privacy);

  changed |= SaveValue(LOC_ASK_STATUS, ProfileKeys::LoctomeAskStatus,
                       settings.loctome.ask_status);

  _changed |= changed;
  return true;
}

#endif /* HAVE_LOCTOME */

std::unique_ptr<Widget>
CreateLoctomeConfigPanel()
{
#ifdef HAVE_LOCTOME
  return std::make_unique<LoctomeConfigPanel>();
#else
  return nullptr;
#endif
}
