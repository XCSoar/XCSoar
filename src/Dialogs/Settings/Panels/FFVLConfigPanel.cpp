// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "FFVLConfigPanel.hpp"
#include "TrackingIntervalChoices.hpp"
#include "Profile/Keys.hpp"
#include "Form/Edit.hpp"
#include "Language/Language.hpp"
#include "Tracking/Features.hpp"
#include "Tracking/FFVL/AppKey.hpp"
#include "Tracking/FFVL/Settings.hpp"
#include "Tracking/TrackingSettings.hpp"
#include "Widget/RowFormWidget.hpp"
#include "Interface.hpp"
#include "UIGlobals.hpp"

#ifdef HAVE_TRACKING

enum ControlIndex {
  FFVL_ENABLED,
  FFVL_INTERVAL,
  FFVL_TRACKER_KEY,
};

class FFVLConfigPanel final
  : public RowFormWidget {
public:
  FFVLConfigPanel()
    :RowFormWidget(UIGlobals::GetDialogLook()) {}

  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;
  bool Save(bool &changed) noexcept override;
};

void
FFVLConfigPanel::Prepare(ContainerWindow &parent,
                         const PixelRect &rc) noexcept
{
  const TrackingSettings &settings =
    CommonInterface::GetComputerSettings().tracking;

  RowFormWidget::Prepare(parent, rc);

  /* Without an app key (see AppKey.cpp — the FFVL does not want it in
     the public source), no position can ever be uploaded, so do not
     let the pilot enable the service. */
  const bool available = !FFVL::GetAppKey().empty();

  AddBoolean(_("Enable"),
             available
             ? ""
             : _("Not available in this build: the FFVL has not issued "
                 "an API key for public XCSoar builds."),
             settings.ffvl.enabled);
  if (!available)
    SetRowEnabled(FFVL_ENABLED, false);

  /* the FFVL server rate-limits, so shorter intervals are not offered */
  AddTrackingIntervalRow(*this, settings.ffvl.interval, FFVL::MIN_INTERVAL);

  AddText(_("Tracker Key"),
          _("Your FFVL tracking key from the tracker tab of your FFVL "
            "intranet."),
          settings.ffvl.tracker_key);
}

bool
FFVLConfigPanel::Save(bool &_changed) noexcept
{
  bool changed = false;

  TrackingSettings &settings =
    CommonInterface::SetComputerSettings().tracking;

  changed |= SaveValue(FFVL_ENABLED, ProfileKeys::FFVLEnabled,
                       settings.ffvl.enabled);

  changed |= SaveValueEnum(FFVL_INTERVAL, ProfileKeys::FFVLTrackingInterval,
                           settings.ffvl.interval);

  changed |= SaveValue(FFVL_TRACKER_KEY, ProfileKeys::FFVLTrackerKey,
                       settings.ffvl.tracker_key);

  _changed |= changed;
  return true;
}

#endif /* HAVE_TRACKING */

std::unique_ptr<Widget>
CreateFFVLConfigPanel()
{
#ifdef HAVE_TRACKING
  return std::make_unique<FFVLConfigPanel>();
#else
  return nullptr;
#endif
}
