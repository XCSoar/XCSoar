// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "LiveTrack24ConfigPanel.hpp"
#include "ConfigListPanel.hpp"
#include "TrackingIntervalChoices.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Profile.hpp"
#include "Form/DataField/Enum.hpp"
#include "Language/Language.hpp"
#include "Tracking/Features.hpp"
#include "Tracking/TrackingSettings.hpp"
#include "Interface.hpp"
#include "util/StaticString.hxx"

#ifdef HAVE_LIVETRACK24

static constexpr StaticEnumChoice vehicle_type_list[] = {
  { LiveTrack24::Settings::VehicleType::GLIDER, N_("Glider") },
  { LiveTrack24::Settings::VehicleType::PARAGLIDER, N_("Paraglider") },
  { LiveTrack24::Settings::VehicleType::POWERED_AIRCRAFT,
    N_("Powered aircraft") },
  { LiveTrack24::Settings::VehicleType::HOT_AIR_BALLOON,
    N_("Hot-air balloon") },
  { LiveTrack24::Settings::VehicleType::HANGGLIDER_FLEX,
    N_("Hangglider (Flex/FAI1)") },
  { LiveTrack24::Settings::VehicleType::HANGGLIDER_RIGID,
    N_("Hangglider (Rigid/FAI5)") },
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

/** LiveTrack24: whether to track, and which account to use. */
class LiveTrack24ConfigPanel final : public ConfigListPanel {
  bool enabled;
  unsigned interval;
  LiveTrack24::Settings::VehicleType vehicle_type;
  StaticString<64> vehicle_name, username, password;
  LiveTrack24::Settings::Privacy privacy;
  bool ask_status;

protected:
  /* virtual methods from class ConfigListPanel */
  void LoadSettings() noexcept override;
  void Fill() noexcept override;

public:
  /* virtual methods from class Widget */
  bool Save(bool &changed) noexcept override;
};

void
LiveTrack24ConfigPanel::LoadSettings() noexcept
{
  const auto &settings =
    CommonInterface::GetComputerSettings().tracking.livetrack24;

  enabled = settings.enabled;
  interval = ClosestTrackingInterval(settings.interval);
  vehicle_type = settings.vehicleType;
  vehicle_name = settings.vehicle_name;
  username = settings.username;
  password = settings.password;
  privacy = settings.privacy;
  ask_status = settings.ask_status;
}

void
LiveTrack24ConfigPanel::Fill() noexcept
{
  AddGroup();

  AddToggleItem(_("Enable"), nullptr, enabled);

  StaticString<16> interval_text;
  FormatTrackingInterval(interval_text, interval);
  AddItem(_("Tracking Interval"), [this](){
    if (PickTrackingInterval(interval))
      Refresh();
  },
          {.value = interval_text.c_str(), .chevron = enabled,
           .disabled = !enabled});

  const bool off = !enabled;
  AddEnumItem(_("Vehicle Type"), _("Type of vehicle used."),
              vehicle_type_list, vehicle_type, off);
  AddTextItem(_("Vehicle Name"), _("Name of vehicle used."),
              vehicle_name, false, off);
  AddTextItem(_("Username"),
              _("Your LiveTrack24 account.  Without an account, no position "
                "is sent."),
              username, false, off);
  AddTextItem(_("Password"), nullptr, password, true, off);
  AddEnumItem(_("Privacy"), _("Who can see your track on LiveTrack24."),
              privacy_list, privacy, off);
  AddToggleItem(_("Ask for the end-of-flight status"),
                _("After landing, ask how the flight ended and report the "
                  "answer to LiveTrack24 (as the LiveTracker24 trackers do "
                  "with their buttons).  When disabled, \"Everything OK\" "
                  "is reported without asking."),
                ask_status, nullptr, off);
}

bool
LiveTrack24ConfigPanel::Save(bool &_changed) noexcept
{
  bool changed = false;

  auto &settings =
    CommonInterface::SetComputerSettings().tracking.livetrack24;

  changed |= Profile::Update(ProfileKeys::LiveTrack24Enabled,
                             settings.enabled, enabled);
  changed |= Profile::Update(ProfileKeys::LiveTrack24TrackingInterval,
                             settings.interval, interval);
  changed |= Profile::Update(ProfileKeys::LiveTrack24TrackingVehicleType,
                             settings.vehicleType, vehicle_type);
  changed |= Profile::Update(ProfileKeys::LiveTrack24TrackingVehicleName,
                             settings.vehicle_name, vehicle_name);

  changed |= Profile::Update(ProfileKeys::LiveTrack24Username,
                             settings.username, username);
  changed |= Profile::Update(ProfileKeys::LiveTrack24Password,
                             settings.password, password);
  changed |= Profile::Update(ProfileKeys::LiveTrack24Privacy,
                             settings.privacy, privacy);
  changed |= Profile::Update(ProfileKeys::LiveTrack24AskStatus,
                             settings.ask_status, ask_status);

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
