// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * The Kobo stages a KoboRoot.tgz, which the Kobo firmware unpacks
 * while it boots (see kobo/rcS); see SoftwareInstall.hpp.
 */

#include "Dialogs/SoftwareInstall.hpp"
#include "Dialogs/JobDialog.hpp"
#include "Dialogs/Message.hpp"
#include "Job/Job.hpp"
#include "Language/Language.hpp"
#include "Repository/FileRepository.hpp"
#include "UIActions.hpp"
#include "UIGlobals.hpp"
#include "Update/Kobo/Package.hpp"
#include "Update/Kobo/RamDisk.hpp"
#include "Update/Version.hpp"
#include "Version.hpp"
#include "system/Error.hxx"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "util/ScopeExit.hxx"

#include <optional>
#include <span>
#include <stdexcept>

/** what the firmware unpacks */
static constexpr char KOBO_ROOT[] = "/mnt/onboard/.kobo/KoboRoot.tgz";

/** the firmware ignores this name */
static constexpr char STAGED[] = "/mnt/onboard/.kobo/KoboRoot.tgz.new";

/** for the program of the package, about 20 MB */
static constexpr char RAM_DISK[] = "/tmp/xcsoar-update";
static constexpr char RAM_DISK_PROGRAM[] = "/tmp/xcsoar-update/xcsoar";
static constexpr std::size_t RAM_DISK_SIZE = 32 * 1024 * 1024;

/**
 * The Ed25519 key which signs official packages: "make
 * KOBO_SIGNING_KEY=HEX", see doc/release.rst.  Without it, this build
 * cannot check a signature.
 */
#ifdef XCSOAR_KOBO_SIGNING_KEY
static constexpr std::byte kobo_signing_key_bytes[]{
  XCSOAR_KOBO_SIGNING_KEY};
static_assert(sizeof(kobo_signing_key_bytes) == 32,
              "KOBO_SIGNING_KEY must have 64 hex digits");
static constexpr std::optional<std::span<const std::byte, 32>>
  kobo_signing_key{kobo_signing_key_bytes};
#else
static constexpr std::optional<std::span<const std::byte, 32>>
  kobo_signing_key{};
#endif

struct VerifyKoboPackageJob final : Job {
  std::optional<KoboPackageSignature> result;

  void Run(OperationEnvironment &env) override {
    result = kobo_signing_key
      ? VerifyKoboPackageSignature(Path{STAGED}, *kobo_signing_key, env)
      : KoboPackageSignature::MISSING;
  }
};

struct ReadKoboPackageVersionJob final : Job {
  std::optional<VersionNumber> result;

  void Run(OperationEnvironment &env) override {
    const KoboRamDisk ram_disk{RAM_DISK, RAM_DISK_SIZE};
    ExtractKoboProgram(Path{STAGED}, Path{RAM_DISK_PROGRAM}, env);
    result = ReadXCSoarVersion(Path{RAM_DISK_PROGRAM});
  }
};

/**
 * Check the signature of the staged package.  Throws if it is
 * refused.
 *
 * @return false if cancelled or refused by the pilot
 */
static bool
CheckSignature(const SoftwareRecord &record)
{
  VerifyKoboPackageJob verify;
  if (!JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                 _("Software Update"), verify, true))
    return false;

  switch (*verify.result) {
  case KoboPackageSignature::VALID:
    return true;

  case KoboPackageSignature::INVALID:
    throw std::runtime_error{"The package has an invalid signature"};

  case KoboPackageSignature::MISSING:
    break;
  }

  /* the XCSoar project signs every package it publishes */
  if (record.source.empty())
    throw std::runtime_error{"The package is not signed"};

  /* nothing vouches for it: the Kobo does not check TLS
     certificates either */
  return ShowMessageBox(_("This package is not signed by the XCSoar "
                          "project, and the Kobo cannot verify the server "
                          "it came from. It gets full access to the "
                          "device. Install it anyway?"),
                        _("Software Update"),
                        MB_YESNO | MB_ICONWARNING) == IDYES;
}

void
DeleteStagedSoftware() noexcept
{
  File::Delete(Path{STAGED});
}

/**
 * Is a KoboRoot.tgz already waiting for the restart, e.g. after
 * "Not Now", or from another tool?  Replacing it would lose that
 * update: tell the pilot, offer to restart, and return true.
 */
static bool
RefusePendingKoboUpdate() noexcept
{
  if (!File::Exists(Path{KOBO_ROOT}))
    return false;

  const MessageBoxButton buttons[]{
    {_("Restart"), IDYES},
    {_("Not Now"), IDCANCEL},
  };

  if (ShowMessageBox(_("An update is waiting for the Kobo to restart. "
                       "Restart before installing another one."),
                     _("Software Update"), buttons) == IDYES &&
      !RefuseSoftwareInstallInFlight())
    UIActions::Exit(UIActions::ExitAction::REBOOT);

  return true;
}

bool
CanInstallSoftware(const SoftwareRecord &record) noexcept
{
  /* official packages must be signed */
  return record.package &&
    (kobo_signing_key || !record.source.empty());
}

bool
InstallSoftware(const SoftwareRecord &record)
{
  if (!CanInstallSoftware(record))
    throw std::runtime_error{"This package cannot be installed"};

  if (RefusePendingKoboUpdate())
    return false;

  AtScopeExit() { File::Delete(Path{STAGED}); };

  if (!DownloadSoftwarePackage(*record.package, Path{STAGED}) ||
      RefuseSoftwareInstallInFlight() ||
      !CheckSignature(record) ||
      RefuseSoftwareInstallInFlight())
    return false;

  /* run the program only now that it is trusted; the version comes
     from the program, not from the index, and this also refuses a
     downgrade */
  ReadKoboPackageVersionJob version;
  if (!JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                 _("Software Update"), version, true))
    return false;

  if (version.result != record.version ||
      !(VersionNumber(XCSoar_Version) < *version.result))
    throw std::runtime_error{
      "The package does not contain the announced version"};

  if (RefuseSoftwareInstallInFlight())
    return false;

  if (!File::Replace(Path{STAGED}, Path{KOBO_ROOT}))
    throw MakeErrno("Failed to stage the package");

  const MessageBoxButton buttons[]{
    {_("Restart"), IDYES},
    {_("Not Now"), IDCANCEL},
  };

  /* the pilot may have taken off while this was open */
  if (ShowMessageBox(_("The new version starts after a restart."),
                     _("Software Update"), buttons) == IDYES &&
      !RefuseSoftwareInstallInFlight())
    UIActions::Exit(UIActions::ExitAction::REBOOT);

  return true;
}
