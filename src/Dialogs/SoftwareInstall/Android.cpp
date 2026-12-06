// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * Android replaces XCSoar with the APK from xcsoar.org after the
 * pilot confirms in Android's installer; see SoftwareInstall.hpp.
 */

#include "Dialogs/SoftwareInstall.hpp"
#include "Android/ApkInstaller.hpp"
#include "Android/Context.hpp"
#include "Android/Main.hpp"
#include "Dialogs/JobDialog.hpp"
#include "Dialogs/Message.hpp"
#include "Job/Job.hpp"
#include "Language/Language.hpp"
#include "Profile/Profile.hpp"
#include "Repository/FileRepository.hpp"
#include "UIGlobals.hpp"
#include "Version.hpp"
#include "java/Global.hxx"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "util/ScopeExit.hxx"

#include <optional>
#include <stdexcept>

struct CheckApkJob final : Job {
  const Path path;
  std::optional<VersionNumber> result;

  explicit CheckApkJob(Path _path) noexcept
    :path(_path) {}

  void Run(OperationEnvironment &) override {
    const auto name =
      ApkInstaller::GetVersionName(Java::GetEnv(), *context, path);
    result = VersionNumber::Parse(name);
    if (!result)
      throw std::runtime_error{"Unknown XCSoar version in the APK"};
  }
};

struct InstallApkJob final : Job {
  const Path path;

  explicit InstallApkJob(Path _path) noexcept
    :path(_path) {}

  void Run(OperationEnvironment &) override {
    ApkInstaller::Install(Java::GetEnv(), *context, path);
  }
};

bool
CanInstallSoftware(const SoftwareRecord &record) noexcept
{
  return record.package.has_value();
}

bool
InstallSoftware(const SoftwareRecord &record)
{
  if (!CanInstallSoftware(record))
    throw std::runtime_error{"This package cannot be installed"};

  /* the app's private cache, which no other app can change between
     the check and the installation */
  const auto apk = AllocatedPath::Build(context->GetCacheDir(Java::GetEnv()),
                                        "XCSoar-update.apk");
  AtScopeExit(&apk) { File::Delete(apk); };

  if (!DownloadSoftwarePackage(*record.package, apk) ||
      RefuseSoftwareInstallInFlight())
    return false;

  /* Android itself verifies the APK signature; this refuses an APK
     which it would refuse only after the pilot confirmed it */
  CheckApkJob check{apk};
  if (!JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                 _("Software Update"), check, true))
    return false;

  if (check.result != record.version ||
      !(VersionNumber(XCSoar_Version) < *check.result))
    throw std::runtime_error{
      "The APK does not contain the announced version"};

  /* Android does not let XCSoar start itself again */
  if (ShowMessageBox(_("XCSoar closes to install the update. Tap the "
                       "notification to start the new version."),
                     _("Software Update"),
                     MB_OKCANCEL | MB_ICONINFORMATION) != IDOK)
    return false;

  /* the pilot may have taken off while this was open */
  if (RefuseSoftwareInstallInFlight())
    return false;

  /* Android stops XCSoar to replace it */
  Profile::Save();

  InstallApkJob install{apk};
  return JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                   _("Software Update"), install, false);
}
