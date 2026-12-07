// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SoftwareUpdate.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/Message.hpp"
#include "Repository/FileRepository.hpp"
#include "Repository/Glue.hpp"
#include "Repository/Parser.hpp"
#include "DataFilePath.hpp"
#include "Language/Language.hpp"
#include "LogFile.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Profile.hpp"
#include "Version.hpp"
#include "io/FileLineReader.hpp"
#include "system/FileUtil.hpp"
#include "system/OpenLink.hpp"
#include "util/StaticString.hxx"

#include <chrono>
#include <cstdlib>
#include <stdexcept>

#ifndef UPDATE_TARGET
#error UPDATE_TARGET is not defined, check build/main.mk
#endif

bool
IsSoftwareUpdateSupported() noexcept
{
#if defined(__linux__) && !defined(KOBO)
  /* only the AppImage comes from xcsoar.org; a distribution package
     is updated by its package manager */
  return std::getenv("APPIMAGE") != nullptr;
#else
  return true;
#endif
}

bool
IsSoftwareUpdateCheckEnabled() noexcept
{
  bool enabled = true;
  Profile::Get(ProfileKeys::UpdateCheck, enabled);
  return enabled && IsSoftwareUpdateSupported();
}

bool
IsRepositoryIndexFresh() noexcept
{
  const auto path = ResolveRepositoryDataPath("repository");
  if (path == nullptr)
    return false;

  const auto modified = File::GetLastModification(path);
  const auto now = std::chrono::system_clock::now();
  return modified <= now && now - modified < std::chrono::hours{24};
}

std::optional<SoftwareRecord>
FindCachedSoftwareUpdate()
{
  const auto path = ResolveRepositoryDataPath("repository");
  if (path == nullptr)
    throw std::runtime_error("No data directory");

  FileRepository repository;
  FileLineReaderA reader(path);
  if (!ParseFileRepository(repository, reader))
    throw std::runtime_error("Malformed repository index");

  const auto *record =
    repository.FindSoftwareUpdate(UPDATE_TARGET,
                                  VersionNumber(XCSoar_Version));
  if (record == nullptr)
    return std::nullopt;

  return *record;
}

StaticString<16>
FormatSoftwareVersion(VersionNumber version) noexcept
{
  return version.toString(version.getPatch() != 0);
}

[[gnu::pure]]
static bool
IsSkipped(const SoftwareRecord &record) noexcept
{
  const char *skipped = Profile::Get(ProfileKeys::UpdateSkippedVersion);
  if (skipped == nullptr)
    return false;

  const auto version = VersionNumber::Parse(skipped);
  return version && *version == record.version;
}

static void
ShowSoftwareUpdate(const SoftwareRecord &record) noexcept
{
  const auto version = FormatSoftwareVersion(record.version);

  StaticString<512> text;
  /* first %s: the new version number, e.g. "7.50"; second %s: the web
     address of its download page */
  text.Format(_("XCSoar %s is available: %s"),
              version.c_str(), record.uri.c_str());

  const MessageBoxButton buttons[]{
#ifndef KOBO
    /* the Kobo has no web browser */
    {_("Open download page"), IDOK},
#endif
    {_("Skip this version"), IDNO},
    {_("Not Now"), IDCANCEL},
  };

  switch (ShowMessageBox(text, _("Software Update"), buttons)) {
  case IDOK:
    OpenLink(record.uri.c_str());
    break;

  case IDNO:
    Profile::Set(ProfileKeys::UpdateSkippedVersion, version.c_str());
    Profile::Save();
    break;
  }
}

/**
 * Has the pilot checked by hand in this session?  Then the result
 * was shown, and the automatic offer, which may arrive with the
 * same index download, must not show it again.
 */
static bool checked_manually = false;

bool
OfferSoftwareUpdate() noexcept
try {
  if (checked_manually)
    return true;

  const auto record = FindCachedSoftwareUpdate();
  if (!record || IsSkipped(*record))
    return false;

  ShowSoftwareUpdate(*record);
  return true;
} catch (...) {
  LogError(std::current_exception(), "Software update check failed");
  return false;
}

void
CheckSoftwareUpdateModal() noexcept
{
  checked_manually = true;

  if (!DownloadRepositoriesModal(true, false))
    return;

  try {
    if (const auto record = FindCachedSoftwareUpdate())
      ShowSoftwareUpdate(*record);
  } catch (...) {
    ShowError(std::current_exception(), _("Software Update"));
  }
}
