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
#include "system/Error.hxx"
#include "system/FileUtil.hpp"
#include "system/OpenLink.hpp"
#include "util/Exception.hxx"
#include "util/StaticString.hxx"
#include "util/UTF8.hpp"

#ifdef HAVE_SOFTWARE_INSTALL
#include "SoftwareInstall.hpp"
#include "Dialogs/CoDialog.hpp"
#include "Interface.hpp"
#include "Operation/Cancelled.hpp"
#include "Operation/PluggableOperationEnvironment.hpp"
#include "UIGlobals.hpp"
#include "co/InvokeTask.hxx"
#include "net/http/CoDownloadToFile.hpp"
#include "net/http/Init.hpp"
#include "util/ScopeExit.hxx"

#include <array>
#endif

#ifdef HAVE_STORAGE_SOFTWARE_INSTALL
#include "Job/Async.hpp"
#include "Job/Job.hpp"
#include "Operation/Operation.hpp"
#include "Dialogs/ComboPicker.hpp"
#include "Dialogs/JobDialog.hpp"
#include "Form/DataField/ComboList.hpp"
#include "Storage/StorageEvents.hpp"
#include "Storage/StorageManager.hpp"
#include "io/CopyStream.hxx"
#include "io/FileOutputStream.hxx"
#include "io/LimitOutputStream.hxx"
#include "io/Reader.hxx"
#include "ui/event/Notify.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#endif

#ifdef ANDROID
#include "Android/ApkInstaller.hpp"
#include "Android/Main.hpp"
#include "java/Global.hxx"
#endif

#include <chrono>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string_view>
#include <system_error>

#ifndef UPDATE_TARGET
#error UPDATE_TARGET is not defined, check build/main.mk
#endif

bool
IsSoftwareUpdateSupported() noexcept
{
#ifdef ANDROID
  /* only the APK from xcsoar.org; Play and F-Droid update their
     builds */
  try {
    return ApkInstaller::IsReleaseBuild(Java::GetEnv(), *context);
  } catch (...) {
    LogError(std::current_exception(),
             "Failed to check the signature of XCSoar");
    return false;
  }
#elif defined(__linux__) && !defined(KOBO)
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

/**
 * Add the software entries of one cached index to @a repository.
 * Throws if the index cannot be read or is malformed; then nothing is
 * added.
 *
 * @param source see SoftwareRecord::source
 */
static void
LoadSoftwareRecords(FileRepository &repository, const char *filename,
                    std::string_view source)
{
  const auto path = ResolveRepositoryDataPath(filename);
  if (path == nullptr)
    throw std::runtime_error("No data directory");

  FileRepository parsed;
  FileLineReaderA reader(path);
  if (!ParseFileRepository(parsed, reader))
    throw std::runtime_error("Malformed repository index");

  for (auto &record : parsed.software) {
    record.source = source;
    repository.software.push_back(std::move(record));
  }
}

std::optional<SoftwareRecord>
FindCachedSoftwareUpdate(bool report_user_errors)
{
  FileRepository repository;

  /* first: on equal versions, the main repository wins */
  std::exception_ptr main_error;
  try {
    LoadSoftwareRecords(repository, "repository", {});
  } catch (...) {
    main_error = std::current_exception();
  }

  for (const auto &repo : GetUserRepositories()) {
    try {
      LoadSoftwareRecords(repository, repo.filename.c_str(), repo.uri);
    } catch (...) {
      const auto error = std::current_exception();

      /* not downloaded yet, or deleted after it failed */
      const auto *system_error = FindNested<std::system_error>(error);
      if (system_error != nullptr && IsFileNotFound(*system_error))
        continue;

      if (report_user_errors)
        std::throw_with_nested(std::runtime_error{repo.uri});

      LogError(error, repo.uri.c_str());
    }
  }

  const auto *record =
    repository.FindSoftwareUpdate(UPDATE_TARGET, UPDATE_ARCHITECTURE,
                                  VersionNumber(XCSoar_Version));
  if (record != nullptr)
    return *record;

  /* without the main repository, "no update" would be a guess */
  if (main_error)
    std::rethrow_exception(main_error);

  return std::nullopt;
}

StaticString<16>
FormatSoftwareVersion(VersionNumber version) noexcept
{
  return version.toString(version.getPatch() != 0);
}

[[gnu::pure]]
static bool
IsSkipped(VersionNumber version) noexcept
{
  const char *skipped = Profile::Get(ProfileKeys::UpdateSkippedVersion);
  if (skipped == nullptr)
    return false;

  const auto parsed = VersionNumber::Parse(skipped);
  return parsed && *parsed == version;
}

static void
SkipVersion(VersionNumber version) noexcept
{
  Profile::Set(ProfileKeys::UpdateSkippedVersion,
               FormatSoftwareVersion(version).c_str());
  Profile::Save();
}

#ifdef HAVE_SOFTWARE_INSTALL

bool
RefuseSoftwareInstallInFlight() noexcept
{
  if (!CommonInterface::Calculated().flight.flying)
    return false;

  ShowMessageBox(_("Not available while flying."), _("Software Update"),
                 MB_OK | MB_ICONWARNING);
  return true;
}

static Co::InvokeTask
CoDownloadPackage(const SoftwarePackage &package, Path path,
                  std::array<std::byte, 32> &sha256,
                  ProgressListener &progress)
{
  const auto ignored_response =
    co_await Net::CoDownloadToFile(*Net::curl, package.uri.c_str(),
                                   nullptr, nullptr, path, &sha256,
                                   progress, package.size);
}

bool
DownloadSoftwarePackage(const SoftwarePackage &package, Path path)
{
  std::array<std::byte, 32> sha256;
  PluggableOperationEnvironment env;
  if (!ShowCoDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                    _("Download"),
                    CoDownloadPackage(package, path, sha256, env), &env))
    return false;

  /* the download stops at the size, but may be shorter */
  if (File::GetSize(path) != package.size)
    throw std::runtime_error{"The download does not have the announced size"};

  if (sha256 != package.sha256)
    throw std::runtime_error{
      "The download does not match its SHA-256 checksum"};

  return true;
}

static bool software_install_running = false;

bool
IsSoftwareInstallRunning() noexcept
{
  return software_install_running;
}

void
RunSoftwareInstall(const std::function<void()> &install) noexcept
{
  if (RefuseSoftwareInstallInFlight())
    return;

  try {
    if (software_install_running)
      throw std::runtime_error{"Another software installation is running"};

    software_install_running = true;
    AtScopeExit() { software_install_running = false; };

    install();
  } catch (const OperationCancelled &) {
    /* the pilot cancelled a copy or a check: not an error */
  } catch (...) {
    ShowError(std::current_exception(), _("Software Update"));
  }
}

#endif

static void
ShowSoftwareUpdate(const SoftwareRecord &record) noexcept
{
  const auto version = FormatSoftwareVersion(record.version);

  StaticString<512> text;
  if (record.source.empty())
    /* first %s: the new version number, e.g. "7.50"; second %s: the
       web address of its download page */
    text.Format(_("XCSoar %s is available: %s"),
                version.c_str(), record.uri.c_str());
  else
    /* first %s: the new version number, e.g. "7.50"; second %s: the
       address of a repository the user added; third %s: the web
       address of the download page */
    text.Format(_("XCSoar %s is announced by the user repository %s: %s"),
                version.c_str(), record.source.c_str(),
                record.uri.c_str());

  /* both addresses come from outside and may be long */
  CropIncompleteUTF8(text.buffer());

  const MessageBoxButton buttons[]{
#ifdef HAVE_SOFTWARE_INSTALL
    {_("Install"), IDYES},
#endif
#ifndef KOBO
    /* the Kobo has no web browser */
    {_("Open download page"), IDOK},
#endif
    {_("Skip this version"), IDNO},
    {_("Not Now"), IDCANCEL},
  };

  std::span<const MessageBoxButton> shown{buttons};
#ifdef HAVE_SOFTWARE_INSTALL
  if (!CanInstallSoftware(record))
    shown = shown.subspan(1);
#endif

  switch (ShowMessageBox(text, _("Software Update"), shown)) {
#ifdef HAVE_SOFTWARE_INSTALL
  case IDYES:
    RunSoftwareInstall([&]{ InstallSoftware(record); });
    break;
#endif

  case IDOK:
    OpenLink(record.uri.c_str());
    break;

  case IDNO:
    SkipVersion(record.version);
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
  if (!record || IsSkipped(record->version))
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

  if (!DownloadRepositoriesModal(true, true))
    return;

  try {
    /* the pilot asked: a repository which is not read is an error */
    const auto record = FindCachedSoftwareUpdate(true);
    if (!record)
      return;

#ifdef HAVE_SOFTWARE_INSTALL
    /* the settings page offers "Download and install" */
    if (CanInstallSoftware(*record))
      return;
#endif

    /* only the download page, or nothing to install here */
    ShowSoftwareUpdate(*record);
  } catch (...) {
    ShowError(std::current_exception(), _("Software Update"));
  }
}

#ifdef HAVE_STORAGE_SOFTWARE_INSTALL

namespace {

struct CopyFromStorageJob final : Job {
  const StorageDevice &device;
  const Path source, destination;

  CopyFromStorageJob(const StorageDevice &_device, Path _source,
                     Path _destination) noexcept
    :device(_device), source(_source), destination(_destination) {}

  void Run(OperationEnvironment &env) override {
    /* not StorageDevice::CopyToLocal(): the file may have grown since
       it was listed, and must not fill the storage */
    const auto reader = device.OpenRead(source);
    FileOutputStream output{destination};
    LimitOutputStream limit{output, MAX_SOFTWARE_PACKAGE_SIZE};
    CopyStream(*reader, limit, &env, reader->GetSize());
    output.Commit();
  }
};

} // anonymous namespace

bool
CopyStoragePackage(const StorageDevice &device, Path name, Path path)
{
  CopyFromStorageJob copy{device, name, path};
  return JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                   _("Software Update"), copy, true);
}

namespace {

/**
 * Lists the packages in a folder and its sub-folders.  The search is
 * bounded: a full USB stick has thousands of files, and on Android
 * each folder is a query of the Storage Access Framework.
 */
struct ListPackagesJob final : Job {
  static constexpr unsigned MAX_DEPTH = 3, MAX_ENTRIES = 2000;

  const StorageDevice &folder;

  /** paths relative to the folder */
  std::vector<std::string> names;

  unsigned n_entries = 0;

  explicit ListPackagesJob(const StorageDevice &_folder) noexcept
    :folder(_folder) {}

  void Run(OperationEnvironment &env) override {
    List({}, 0, env);
    std::sort(names.begin(), names.end());
  }

private:
  void List(const std::string &directory, unsigned depth,
            OperationEnvironment &env) {
    for (const auto &entry : folder.ListEntries(Path{directory.c_str()})) {
      if (env.IsCancelled() || ++n_entries > MAX_ENTRIES)
        return;

      /* hidden, e.g. a trash folder */
      if (entry.name.starts_with('.'))
        continue;

      const auto path = directory.empty()
        ? entry.name
        : directory + '/' + entry.name;

      if (!entry.is_directory) {
        /* refuse a huge file before copying it */
        if (IsSoftwarePackageFile(entry.name) && entry.size &&
            *entry.size <= MAX_SOFTWARE_PACKAGE_SIZE)
          names.push_back(path);
      } else if (depth < MAX_DEPTH)
        List(path, depth + 1, env);
    }
  }
};

} // anonymous namespace

void
ShowSoftwareFolder(const StorageDevice &folder) noexcept
try {
  ListPackagesJob list{folder};
  if (!JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                 _("Software Update"), list, true))
    return;

  if (list.names.empty()) {
    ShowMessageBox(_("No XCSoar package was found in this folder."),
                   _("Software Update"), MB_OK | MB_ICONINFORMATION);
    return;
  }

  ComboList combo;
  for (const auto &name : list.names)
    combo.Append(name.c_str());

  const int i = ComboPicker(_("Install from file"), combo);
  if (i < 0)
    return;

  RunSoftwareInstall([&]{
    InstallStoragePackage(folder, list.names[i]);
  });
} catch (...) {
  ShowError(std::current_exception(), _("Software Update"));
}

bool
CanInstallSoftwareFromFile() noexcept
{
  return IsSoftwareUpdateSupported() && CanInstallFromStorage();
}

void
InstallSoftwareFromFile() noexcept
{
  if (RefuseSoftwareInstallInFlight())
    return;

  try {
    ChooseSoftwarePackage();
  } catch (...) {
    ShowError(std::current_exception(), _("Software Update"));
  }
}

namespace {

/** A package in the top-level folder of a storage device. */
struct StoragePackage {
  std::shared_ptr<StorageDevice> device;
  std::string name;

  /** from the file name; only decides what is offered */
  VersionNumber version;
};

/**
 * Lists the top-level folder of storage devices and finds the newest
 * package for this build.  Sub-folders are not searched.
 */
struct ScanStorageJob final : Job {
  std::vector<std::shared_ptr<StorageDevice>> devices;
  std::optional<StoragePackage> result;

  void Run(OperationEnvironment &env) override {
    for (const auto &device : devices) {
      if (env.IsCancelled())
        return;

      try {
        for (const auto &entry : device->ListEntries(Path{""})) {
          if (entry.is_directory || !entry.size ||
              *entry.size > MAX_SOFTWARE_PACKAGE_SIZE)
            continue;

          const auto version = MatchStoragePackage(entry.name);
          if (version && (!result || result->version < *version))
            result = StoragePackage{device, entry.name, *version};
        }
      } catch (...) {
        /* e.g. removed again; nothing to offer from it */
        LogError(std::current_exception(), device->Name().c_str());
      }
    }
  }
};

void
ShowStorageSoftwareUpdate(const StoragePackage &package) noexcept
{
  StaticString<256> text;
  /* first %s: the version number, e.g. "7.50"; second %s: the name
     of a USB stick or SD card */
  text.Format(_("XCSoar %s was found on %s."),
              FormatSoftwareVersion(package.version).c_str(),
              package.device->Label().c_str());
  CropIncompleteUTF8(text.buffer());

  const MessageBoxButton buttons[]{
    {_("Install"), IDYES},
    {_("Skip this version"), IDNO},
    {_("Not Now"), IDCANCEL},
  };

  switch (ShowMessageBox(text, _("Software Update"), buttons)) {
  case IDYES:
    RunSoftwareInstall([&]{
      InstallStoragePackage(*package.device, package.name);
    });
    break;

  case IDNO:
    SkipVersion(package.version);
    break;
  }
}

/**
 * Scans inserted removable storage in a thread and offers a newer
 * package found there.
 */
class StorageSoftwareUpdate final : public StorageEventListener {
  StorageManager &manager;

  UI::Notify notify{[this]{ OnScanFinished(); }};
  AsyncJobRunner runner;
  QuietOperationEnvironment env;
  ScanStorageJob job;

  /** inserted while a scan was running; scanned next */
  std::vector<std::shared_ptr<StorageDevice>> pending;

  /** is a message box of ours open?  Offer one at a time. */
  bool offering = false;

public:
  explicit StorageSoftwareUpdate(StorageManager &_manager) noexcept
    :manager(_manager) {
    manager.AddEventListener(*this);

    /* a device inserted before XCSoar started sends no event */
    OnStorageEvent({StorageEvent::Available, manager.GetDevices()});
  }

  ~StorageSoftwareUpdate() noexcept {
    manager.RemoveEventListener(*this);

    if (runner.IsBusy()) {
      runner.Cancel();
      try {
        runner.Wait();
      } catch (...) {
        /* shutting down: nobody to offer anything to */
        LogError(std::current_exception(), "Storage update scan failed");
      }
    }
  }

private:
  void StartScan() noexcept {
    if (runner.IsBusy() || pending.empty())
      return;

    job.devices = std::move(pending);
    pending.clear();
    job.result.reset();

    try {
      runner.Start(&job, env, &notify);
    } catch (...) {
      /* e.g. no thread: try again at the next storage event */
      LogError(std::current_exception(), "Storage update scan failed");
      pending = std::move(job.devices);
      job.devices.clear();
    }
  }

  void OnScanFinished() noexcept {
    try {
      runner.Wait();
    } catch (...) {
      LogError(std::current_exception(), "Storage update scan failed");
    }

    auto found = std::move(job.result);
    job.result.reset();
    job.devices.clear();
    StartScan();

    if (found)
      Offer(*found);
  }

  void Offer(const StoragePackage &package) noexcept {
    /* a modal dialog would distract the pilot; insert it again on
       the ground */
    if (offering || IsSoftwareInstallRunning() ||
        CommonInterface::Calculated().flight.flying ||
        !(VersionNumber(XCSoar_Version) < package.version) ||
        IsSkipped(package.version) || !CanInstallFromStorage())
      return;

    offering = true;
    ShowStorageSoftwareUpdate(package);
    offering = false;
  }

  /* virtual methods from class StorageEventListener */
  void OnStorageEvent(const StorageEventInfo &info) noexcept override {
    if (info.type != StorageEvent::Available ||
        CommonInterface::Calculated().flight.flying ||
        !IsSoftwareUpdateCheckEnabled() || !CanInstallFromStorage())
      return;

    for (const auto &device : info.devices)
      if (device->GetKind() == StorageDevice::Kind::Removable)
        if (auto folder = GetStoragePackageFolder(device))
          pending.push_back(std::move(folder));

    StartScan();
  }
};

} // anonymous namespace

std::unique_ptr<StorageEventListener>
CreateStorageSoftwareUpdate(StorageManager &manager) noexcept
{
  return std::make_unique<StorageSoftwareUpdate>(manager);
}

#endif
