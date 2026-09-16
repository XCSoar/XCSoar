// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "WeGlideConfigPanel.hpp"
#include "ConfigListPanel.hpp"
#include "net/client/WeGlide/Settings.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Profile.hpp"
#include "Language/Language.hpp"
#include "Interface.hpp"
#include "util/StaticString.hxx"

#ifdef HAVE_HTTP
#include "Dialogs/Settings/WeGlideDeviceSignIn.hpp"
#endif

/** The WeGlide account, and what it is used for. */
class WeGlideConfigPanel final : public ConfigListPanel {
  bool enabled, automatic_upload, download_declared, declare_logger;

protected:
  /* virtual methods from class ConfigListPanel */
  void LoadSettings() noexcept override;
  void Fill() noexcept override;

public:
  /* virtual methods from class Widget */
  bool Save(bool &changed) noexcept override;
};

void
WeGlideConfigPanel::LoadSettings() noexcept
{
  const WeGlideSettings &weglide =
    CommonInterface::GetComputerSettings().weglide;

  enabled = weglide.enabled;
  automatic_upload = weglide.automatic_upload;
  download_declared = weglide.download_declared;
  declare_logger = weglide.declare_logger;
}

void
WeGlideConfigPanel::Fill() noexcept
{
  AddGroup();

  AddToggleItem(_("Enable"),
                _("Allow download of declared tasks from Weglide in the Task Manager."),
                enabled);

  StaticString<512> help;
  help.Format(_("Asks whether to upload flight to %s, after flight is "
                "downloaded from external logger."),
              "WeGlide");
  AddToggleItem(_("Automatic Upload"), help.c_str(),
                automatic_upload, nullptr, !enabled);

#ifdef HAVE_HTTP
  help.Format(_("When XCSoar starts, download the task declared on %s and set "
                "it as the active task. The task file stored on this device "
                "is kept."),
              "WeGlide");
  AddToggleItem(_("Download Declaration"), help.c_str(),
                download_declared, nullptr, !enabled);

  AddToggleItem(_("Auto declare"),
                _("When XCSoar starts, declare the active task to each logger "
                  "once that logger is connected and has a GPS fix. XCSoar "
                  "waits until a Download Declaration has finished."),
                declare_logger, nullptr, !enabled);

  if (WeGlideAccountConnected())
    AddButton(C_("Button", "Disconnect"), [this](){
      ForgetWeGlideAccount();
      Refresh();
    });
  else if (enabled)
    AddButton(C_("Button", "Connect"), [this](){
      RunWeGlideDeviceSignIn();
      Refresh();
    });
#endif
}

bool
WeGlideConfigPanel::Save(bool &_changed) noexcept
{
  bool changed = false;

  auto &weglide = CommonInterface::SetComputerSettings().weglide;

  changed |= Profile::Update(ProfileKeys::WeGlideAutomaticUpload,
                             weglide.automatic_upload, automatic_upload);

#ifdef HAVE_HTTP
  changed |= Profile::Update(ProfileKeys::WeGlideDownloadDeclared,
                             weglide.download_declared, download_declared);
  changed |= Profile::Update(ProfileKeys::WeGlideDeclareLogger,
                             weglide.declare_logger, declare_logger);
#endif

  changed |= Profile::Update(ProfileKeys::WeGlideEnabled,
                             weglide.enabled, enabled);

  _changed |= changed;

  return true;
}

std::unique_ptr<Widget>
CreateWeGlideConfigPanel() noexcept
{
  return std::make_unique<WeGlideConfigPanel>();
}
