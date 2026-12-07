// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "UpdateConfigPanel.hpp"
#include "Dialogs/SoftwareUpdate.hpp"
#ifdef HAVE_SOFTWARE_INSTALL
#include "Dialogs/SoftwareInstall.hpp"
#endif
#include "Language/Language.hpp"
#include "LogFile.hpp"
#include "Profile/Keys.hpp"
#include "Repository/FileRepository.hpp"
#include "UIGlobals.hpp"
#include "Version.hpp"
#include "Widget/RowFormWidget.hpp"
#include "system/Error.hxx"
#include "util/Exception.hxx"
#include "util/ScopeExit.hxx"

#include <cassert>
#include <optional>

enum ControlIndex {
  VERSION,
  AVAILABLE,
  CHECK,
  CHECK_NOW,
#ifdef HAVE_SOFTWARE_INSTALL
  INSTALL,
#endif
};

class UpdateConfigPanel final : public RowFormWidget {
#ifdef HAVE_SOFTWARE_INSTALL
  /** The release "Available" shows, if XCSoar can install it. */
  std::optional<SoftwareRecord> installable;
#endif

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
#ifdef HAVE_SOFTWARE_INSTALL
  installable.reset();
  /* on every return below */
  AtScopeExit(this) { SetRowEnabled(INSTALL, installable.has_value()); };
#endif

  try {
    const auto record = FindCachedSoftwareUpdate();
    if (!record) {
      SetText(AVAILABLE, _("XCSoar is up to date."));
      return;
    }

    SetText(AVAILABLE, FormatSoftwareVersion(record->version));
#ifdef HAVE_SOFTWARE_INSTALL
    if (CanInstallSoftware(*record))
      installable = *record;
#endif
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

  AddBoolean(_("Check automatically"),
             _("At startup, download the list of XCSoar releases at most "
               "once a day, and tell you when a new one is available."),
             IsSoftwareUpdateCheckEnabled());

  AddButton(_("Check now"), [this]{
    CheckSoftwareUpdateModal();
    UpdateAvailable();
  });

#ifdef HAVE_SOFTWARE_INSTALL
  AddButton(_("Download and install"), [this]{
    /* the row is disabled without one */
    assert(installable);
    RunSoftwareInstall([this]{ InstallSoftware(*installable); });
  });
#endif

  /* only now that the "Download and install" row exists */
  UpdateAvailable();

#ifdef HAVE_STORAGE_SOFTWARE_INSTALL
  if (CanInstallSoftwareFromFile()) {
    AddButton(_("Install from file"), []{
      InstallSoftwareFromFile();
    });

#ifdef ANDROID
    AddButton(_("Update folder"), []{
      ChooseSoftwareUpdateFolder();
    });
#endif
  }
#endif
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
