// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * The Linux AppImage replaces itself; see SoftwareInstall.hpp.
 */

#include "Dialogs/SoftwareInstall.hpp"
#include "Dialogs/JobDialog.hpp"
#include "Dialogs/Message.hpp"
#include "Job/Job.hpp"
#include "Language/Language.hpp"
#include "Repository/FileRepository.hpp"
#include "UIGlobals.hpp"
#include "Update/AppImage/AppImage.hpp"
#include "Update/AppImage/Signature.hpp"
#include "Update/Version.hpp"
#include "Version.hpp"
#include "system/Error.hxx"
#include "system/FileUtil.hpp"
#include "util/ScopeExit.hxx"

#include <optional>
#include <stdexcept>

/**
 * Where to install the package of @a record, or nullptr if it cannot
 * be installed here.
 */
static AllocatedPath
FindInstallTarget(const SoftwareRecord &record) noexcept
{
  /* one image per CPU; FindCachedSoftwareUpdate() has matched the
     architecture already, but an entry without one is not for us */
  return record.package && !record.architecture.empty()
    ? FindReplaceableAppImage()
    : nullptr;
}

struct VerifyAppImageJob final : Job {
  const Path path;
  AppImageSignature result;

  explicit VerifyAppImageJob(Path _path) noexcept
    :path(_path) {}

  void Run(OperationEnvironment &env) override {
    result = VerifyAppImageSignature(path, XCSOAR_APPIMAGE_SIGNING_KEY, env);
  }
};

struct ReadVersionJob final : Job {
  const Path path;
  std::optional<VersionNumber> result;

  explicit ReadVersionJob(Path _path) noexcept
    :path(_path) {}

  void Run(OperationEnvironment &) override {
    result = ReadXCSoarVersion(path);
  }
};

/**
 * Check a staged AppImage and move it over @a target: the signature,
 * then (by running it) its version.  Throws on error.
 *
 * @param require_signature refuse an unsigned image instead of
 * asking the pilot
 * @param announced the version the image must contain; if not set, it
 * only needs to be newer than the running XCSoar
 * @return false if cancelled or refused
 */
static bool
InstallStagedAppImage(Path staged, Path target, bool require_signature,
                      std::optional<VersionNumber> announced)
{
  if (RefuseSoftwareInstallInFlight())
    return false;

  VerifyAppImageJob verify{staged};
  if (!JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                 _("Software Update"), verify, true))
    return false;

  switch (verify.result) {
  case AppImageSignature::VALID:
    break;

  case AppImageSignature::INVALID:
    throw std::runtime_error{"The AppImage has an invalid signature"};

  case AppImageSignature::MISSING:
    if (require_signature)
      throw std::runtime_error{"The AppImage is not signed"};

    if (ShowMessageBox(_("This AppImage is not signed by the XCSoar "
                         "project. Install it anyway?"),
                       _("Software Update"),
                       MB_YESNO | MB_ICONWARNING) != IDYES)
      return false;
    break;
  }

  /* run the image only now that it is trusted; the version comes
     from the image, not from the index or the file name, and this
     also refuses a downgrade */
  ReadVersionJob version{staged};
  if (!JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                 _("Software Update"), version, true))
    return false;

  if ((announced && version.result != announced) ||
      !(VersionNumber(XCSoar_Version) < *version.result))
    throw std::runtime_error{
      "The AppImage does not contain the announced version"};

  if (RefuseSoftwareInstallInFlight())
    return false;

  if (!File::Replace(staged, target))
    throw MakeErrno("Failed to replace the AppImage");

  return true;
}

/**
 * Download, check and install the AppImage of @a record over
 * @a target.  Throws on error.
 *
 * @return false if cancelled or refused
 */
static bool
InstallAppImage(const SoftwareRecord &record, Path target)
{
  /* next to the target, so the final rename() is atomic */
  const auto staged = target + ".new";
  AtScopeExit(&staged) { File::Delete(staged); };

  if (!DownloadSoftwarePackage(*record.package, staged))
    return false;

  /* the XCSoar project signs every image it publishes */
  return InstallStagedAppImage(staged, target, record.source.empty(),
                               record.version);
}

bool
CanInstallSoftware(const SoftwareRecord &record) noexcept
{
  return FindInstallTarget(record) != nullptr;
}

bool
InstallSoftware(const SoftwareRecord &record)
{
  const auto target = FindInstallTarget(record);
  if (target == nullptr)
    throw std::runtime_error{"XCSoar cannot replace its AppImage"};

  if (!InstallAppImage(record, target))
    return false;

  ShowMessageBox(_("The new version starts the next time you "
                   "start XCSoar."),
                 _("Software Update"), MB_OK | MB_ICONINFORMATION);
  return true;
}
