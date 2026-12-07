// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * Android replaces XCSoar with the APK from xcsoar.org, or one from
 * the update folder the pilot chose, after the pilot confirms in
 * Android's installer; see SoftwareInstall.hpp.
 */

#include "Dialogs/SoftwareInstall.hpp"
#include "Android/ApkInstaller.hpp"
#include "Android/Context.hpp"
#include "Android/Main.hpp"
#include "Android/NativeView.hpp"
#include "Android/SAFHelper.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/JobDialog.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/SoftwareUpdate.hpp"
#include "Job/Job.hpp"
#include "Language/Language.hpp"
#include "Profile/Profile.hpp"
#include "LogFile.hpp"
#include "Repository/FileRepository.hpp"
#include "Storage/android/AndroidSAFStorageDevice.hpp"
#include "Storage/android/SAFReader.hpp"
#include "Update/ApkFileName.hpp"
#include "UIGlobals.hpp"
#include "Version.hpp"
#include "java/Global.hxx"
#include "io/CopyStream.hxx"
#include "io/FileOutputStream.hxx"
#include "io/LimitOutputStream.hxx"
#include "java/String.hxx"
#include "thread/Mutex.hxx"
#include "ui/event/Globals.hpp"
#include "ui/event/Queue.hpp"
#include "util/Compiler.h"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "util/ScopeExit.hxx"

#include <cassert>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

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

/**
 * The app's private cache, which no other app can change between the
 * check and the installation.
 */
static AllocatedPath
GetStagedApkPath()
{
  return AllocatedPath::Build(context->GetCacheDir(Java::GetEnv()),
                              "XCSoar-update.apk");
}

/**
 * Check the APK at @a apk and hand it to Android.  Throws on error.
 *
 * @param announced the version the APK must contain; if not set, it
 * only needs to be newer than the running XCSoar
 * @return false if cancelled or refused
 */
static bool
InstallApk(Path apk, std::optional<VersionNumber> announced)
{
  if (RefuseSoftwareInstallInFlight())
    return false;

  /* Android itself verifies the APK signature; this refuses an APK
     which it would refuse only after the pilot confirmed it */
  CheckApkJob check{apk};
  if (!JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                 _("Software Update"), check, true))
    return false;

  if (announced && check.result != announced)
    throw std::runtime_error{
      "The APK does not contain the announced version"};

  if (!(VersionNumber(XCSoar_Version) < *check.result))
    throw std::runtime_error{"The APK is not newer than XCSoar"};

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

void
DeleteStagedSoftware() noexcept
try {
  File::Delete(GetStagedApkPath());
} catch (...) {
  LogError(std::current_exception(), "Failed to delete the staged APK");
}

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

  const auto apk = GetStagedApkPath();
  AtScopeExit(&apk) { File::Delete(apk); };

  return DownloadSoftwarePackage(*record.package, apk) &&
    InstallApk(apk, record.version);
}

bool
CanInstallFromStorage() noexcept
{
  /* SoftwareUpdate.cpp checks that this is the release APK */
  return true;
}

std::optional<VersionNumber>
MatchStoragePackage(std::string_view name) noexcept
{
  /* the version is in the name because a background scan cannot
     afford to copy every APK to read it; see doc/release.rst */
  return ParseApkFileName(name);
}

bool
IsSoftwarePackageFile(std::string_view name) noexcept
{
  return name.ends_with(".apk");
}

std::shared_ptr<StorageDevice>
GetStoragePackageFolder(std::shared_ptr<StorageDevice> device) noexcept
try {
  /* only the folder the pilot chose for updates on this volume, not
     the one of file management (see SAFHelper.persistUpdateTree()) */
  const auto *volume =
    dynamic_cast<const AndroidSAFStorageDevice *>(device.get());
  if (volume == nullptr || saf_helper == nullptr)
    return nullptr;

  auto uri = saf_helper->GetUpdateTree(Java::GetEnv(),
                                       volume->GetUuid().c_str());
  if (uri.empty())
    return nullptr;

  return std::make_shared<AndroidSAFStorageDevice>(*saf_helper,
                                                   volume->GetUuid(),
                                                   volume->Label(), true,
                                                   std::move(uri));
} catch (...) {
  LogError(std::current_exception(), "Failed to find the update folder");
  return nullptr;
}

void
ChooseSoftwarePackage()
{
  if (saf_helper == nullptr)
    throw std::runtime_error{"Android's storage access is not available"};

  /* continues in onSoftwareFileChosen() */
  native_view->LaunchSoftwareFilePicker(Java::GetEnv());
}

void
ChooseSoftwareUpdateFolder() noexcept
{
  if (RefuseSoftwareInstallInFlight())
    return;

  if (saf_helper == nullptr) {
    ShowError(std::make_exception_ptr(std::runtime_error{
          "Android's storage access is not available"}),
      _("Software Update"));
    return;
  }

  /* continues in onSoftwareFolderChosen() */
  native_view->LaunchSAFUpdatePicker(Java::GetEnv());
}

/**
 * Copies a single document, e.g. one the pilot picked, to a file.
 * Both arguments are borrowed; they must outlive the job.
 */
struct CopyDocumentJob final : Job {
  const char *const uri;
  const Path destination;

  CopyDocumentJob(const char *_uri, Path _destination) noexcept
    :uri(_uri), destination(_destination) {}

  void Run(OperationEnvironment &env) override {
    JNIEnv *const java_env = Java::GetEnv();

    /* refuse a huge file before copying it */
    const auto size = saf_helper->GetDocumentSize(java_env, uri);
    if (!size || *size > MAX_SOFTWARE_PACKAGE_SIZE)
      throw std::runtime_error{"The file is too large, or of unknown size"};

    const auto stream = saf_helper->OpenDocument(java_env, uri);
    if (!stream)
      throw std::runtime_error{"Cannot read the file"};

    SAFReader reader{java_env, stream.Get()};
    FileOutputStream output{destination};
    /* the provider's size may be wrong */
    LimitOutputStream limit{output, MAX_SOFTWARE_PACKAGE_SIZE};
    CopyStream(reader, limit, &env, *size);
    output.Commit();
  }
};

/**
 * Copy, check and install the APK at @a uri.  Throws on error.
 */
static void
InstallDocument(const char *uri)
{
  const auto apk = GetStagedApkPath();
  AtScopeExit(&apk) { File::Delete(apk); };

  CopyDocumentJob copy{uri, apk};
  if (!JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                 _("Software Update"), copy, true))
    return;

  /* the version comes from the APK */
  InstallApk(apk, std::nullopt);
}

/**
 * Written by the JNI callbacks, read on the UI thread.
 */
static Mutex chosen_mutex;

/** std::nullopt if Android refused the grant */
static std::optional<std::string> chosen_folder;

static std::string chosen_file;

/** Android's reason why a picker did not open */
static std::string picker_error;

static void
ShowChosenSoftwareFolder(void *) noexcept
{
  std::optional<std::string> uri;
  {
    const std::lock_guard lock{chosen_mutex};
    uri = std::move(chosen_folder);
  }

  if (RefuseSoftwareInstallInFlight())
    return;

  if (!uri) {
    ShowError(std::make_exception_ptr(std::runtime_error{
          "Android refused access to this folder"}),
      _("Software Update"));
    return;
  }

  /* ChooseSoftwareUpdateFolder() has checked it */
  assert(saf_helper != nullptr);

  const AndroidSAFStorageDevice folder{*saf_helper, "update", "", false,
                                       std::move(*uri)};
  ShowSoftwareFolder(folder);
}

static void
InstallChosenSoftwareFile(void *) noexcept
{
  std::string uri;
  {
    const std::lock_guard lock{chosen_mutex};
    uri = std::move(chosen_file);
  }

  /* ChooseSoftwarePackage() has checked it */
  assert(saf_helper != nullptr);

  RunSoftwareInstall([&]{ InstallDocument(uri.c_str()); });
}

static void
RunOnUIThread(void (*callback)(void *) noexcept) noexcept
{
  if (UI::event_queue != nullptr)
    UI::event_queue->InjectCall(callback, nullptr);
}

extern "C"
gcc_visibility_default
void
Java_org_xcsoar_XCSoar_onSoftwareFolderChosen(JNIEnv *env, jclass,
                                              jstring tree_uri) noexcept
try {
  {
    const std::lock_guard lock{chosen_mutex};
    /* null: Android refused the grant */
    chosen_folder = tree_uri != nullptr
      ? std::optional{Java::String::ToString(env, tree_uri)}
      : std::nullopt;
  }

  RunOnUIThread(ShowChosenSoftwareFolder);
} catch (...) {
  /* e.g. std::bad_alloc, which would terminate XCSoar here */
  LogError(std::current_exception(), "Failed to receive the update folder");
}

extern "C"
gcc_visibility_default
void
Java_org_xcsoar_XCSoar_onSoftwareFileChosen(JNIEnv *env, jclass,
                                            jstring uri) noexcept
try {
  /* XCSoar.onActivityResult() passes only a picked document */
  assert(uri != nullptr);

  {
    const std::lock_guard lock{chosen_mutex};
    chosen_file = Java::String::ToString(env, uri);
  }

  RunOnUIThread(InstallChosenSoftwareFile);
} catch (...) {
  /* e.g. std::bad_alloc, which would terminate XCSoar here */
  LogError(std::current_exception(), "Failed to receive the chosen file");
}

static void
ShowSoftwarePickerError(void *) noexcept
{
  std::string message;
  {
    const std::lock_guard lock{chosen_mutex};
    message = std::move(picker_error);
  }

  ShowError(std::make_exception_ptr(std::runtime_error{
        "Android could not open the picker: " + message}),
    _("Software Update"));
}

extern "C"
gcc_visibility_default
void
Java_org_xcsoar_XCSoar_onSoftwarePickerFailed(JNIEnv *env, jclass,
                                              jstring message) noexcept
try {
  /* XCSoar.java passes Throwable.toString(), never null */
  assert(message != nullptr);

  {
    const std::lock_guard lock{chosen_mutex};
    picker_error = Java::String::ToString(env, message);
  }

  RunOnUIThread(ShowSoftwarePickerError);
} catch (...) {
  /* e.g. std::bad_alloc, which would terminate XCSoar here */
  LogError(std::current_exception(), "Failed to receive the picker error");
}

bool
InstallStoragePackage(const StorageDevice &device, std::string_view name)
{
  const auto apk = GetStagedApkPath();
  AtScopeExit(&apk) { File::Delete(apk); };

  /* the version comes from the APK, not from its name */
  return CopyStoragePackage(device, Path{std::string{name}.c_str()}, apk) &&
    InstallApk(apk, std::nullopt);
}
