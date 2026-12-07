// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "UpdateConfigPanel.hpp"
#include "Dialogs/SoftwareUpdate.hpp"
#include "Language/Language.hpp"
#include "LogFile.hpp"
#include "Profile/Keys.hpp"
#include "UIGlobals.hpp"
#include "Version.hpp"
#include "Widget/RowFormWidget.hpp"
#include "system/Error.hxx"
#include "util/Exception.hxx"

enum ControlIndex {
  VERSION,
  AVAILABLE,
  CHECK,
};

class UpdateConfigPanel final : public RowFormWidget {
  void UpdateAvailable() noexcept;

public:
  UpdateConfigPanel() noexcept
    :RowFormWidget(UIGlobals::GetDialogLook()) {}

  void Prepare(ContainerWindow &parent,
               const PixelRect &rc) noexcept override;
  bool Save(bool &changed) noexcept override;
};

void
UpdateConfigPanel::UpdateAvailable() noexcept
{
  try {
    if (const auto record = FindCachedSoftwareUpdate())
      SetText(AVAILABLE, FormatSoftwareVersion(record->version));
    else
      SetText(AVAILABLE, _("XCSoar is up to date."));
  } catch (...) {
    const auto error = std::current_exception();
    LogError(error, "Software update check failed");

    /* no index yet means: not checked yet; anything else is an error
       the pilot should see */
    const auto *system_error = FindNested<std::system_error>(error);
    if (system_error != nullptr && IsFileNotFound(*system_error))
      SetText(AVAILABLE, _("Unknown"));
    else
      SetText(AVAILABLE, GetFullMessage(error).c_str());
  }
}

void
UpdateConfigPanel::Prepare(ContainerWindow &parent,
                           const PixelRect &rc) noexcept
{
  RowFormWidget::Prepare(parent, rc);

  AddReadOnly(_("Version"), nullptr, XCSoar_VersionLong);
  AddReadOnly(_("Available"),
              _("The newest release, as of the last check."), "");
  UpdateAvailable();

  AddBoolean(_("Check automatically"),
             _("At startup, download the list of XCSoar releases at most "
               "once a day, and tell you when a new one is available."),
             IsSoftwareUpdateCheckEnabled());

  AddButton(_("Check now"), [this]{
    CheckSoftwareUpdateModal();
    UpdateAvailable();
  });
}

bool
UpdateConfigPanel::Save(bool &changed) noexcept
{
  bool enabled = IsSoftwareUpdateCheckEnabled();
  changed |= SaveValue(CHECK, ProfileKeys::UpdateCheck, enabled);
  return true;
}

std::unique_ptr<Widget>
CreateUpdateConfigPanel()
{
  return std::make_unique<UpdateConfigPanel>();
}
