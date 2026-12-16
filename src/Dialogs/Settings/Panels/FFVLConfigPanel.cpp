// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "FFVLConfigPanel.hpp"
#include "TrackingIntervalChoices.hpp"
#include "Profile/Keys.hpp"
#include "Form/Edit.hpp"
#include "Language/Language.hpp"
#include "Tracking/Features.hpp"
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

  AddBoolean(_("Enable"), "", settings.ffvl.enabled);

  AddTrackingIntervalRow(*this, settings.ffvl.interval);

  AddText(_("Tracker Key"),
          _("Your FFVL tracking key from the tracker tab of your FFVL "
            "intranet. On the FFVL test platform (data-test.ffvl.fr), "
            "the API key can be used as the pilot key."),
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
