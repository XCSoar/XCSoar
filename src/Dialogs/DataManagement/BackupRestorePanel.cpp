// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "BackupRestorePanel.hpp"
#include "StorageLocationPickerDialog.hpp"
#include "Formatter/FileMetadataFormatter.hpp"
#include "io/TarBackup.hpp"
#include "Profile/Profile.hpp"
#include "Repository/FileType.hpp"
#include "io/OutputStream.hxx"
#include "io/Reader.hxx"
#include "Dialogs/Message.hpp"
#include "Dialogs/JobDialog.hpp"
#include "Dialogs/WidgetDialog.hpp"
#include "Job/Job.hpp"
#include "Operation/Operation.hpp"
#include "UIGlobals.hpp"
#include "Look/DialogLook.hpp"
#include "Widget/PropertyWidgetContainer.hpp"
#include "Widget/ListWidget.hpp"
#include "system/FileUtil.hpp"
#include "util/StaticString.hxx"
#include "Language/Language.hpp"
#include "Language/FormatText.hpp"
#include "LocalPath.hpp"
#include "Renderer/TwoTextRowsRenderer.hpp"
#include "time/BrokenDateTime.hpp"
#include "Dialogs/ComboPicker.hpp"
#include "Form/DataField/ComboList.hpp"
#include "fmt/format.h"
#include "Storage/StorageUtil.hpp"
#include "Storage/StorageDevice.hpp"
#include "Interface.hpp"
#include "Logger/Logger.hpp"
#include "Logger/NMEALogger.hpp"
#include "Components.hpp"
#include "BackendComponents.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

/**
 * The files the running program is writing right now: the NMEA log
 * and the IGC file of the active logger.  They cannot be read on
 * Windows while they are open, and they are incomplete anyway.
 */
static std::vector<std::string>
CollectFilesInUse(Path root)
{
  std::vector<std::string> names;

  if (backend_components == nullptr)
    return names;

  const auto add = [&names, root](Path path){
    auto name = MakeArchiveNameIfUnderRoot(path, root);
    if (!name.empty())
      names.emplace_back(std::move(name));
  };

  if (backend_components->nmea_logger != nullptr)
    add(backend_components->nmea_logger->GetPath());

  if (backend_components->igc_logger != nullptr)
    add(backend_components->igc_logger->GetActivePath());

  return names;
}

// Backup job: creates a tarball of primary data path
struct BackupJob final : public Job {
  AllocatedPath target_device;
  std::string tar_name;
  unsigned &created_files;

  /** the files the loggers are writing; excluded from the archive */
  std::vector<std::string> files_in_use;

  bool aborted{false};
  std::string error_message;

  BackupJob(Path target, const std::string &name, unsigned &c) noexcept
    : target_device(target), tar_name(name), created_files(c) {}

  void Run(OperationEnvironment &env) override {
    env.SetText(_("Creating backup"));

    AllocatedPath primary = GetPrimaryDataPath();
    if (primary == nullptr) {
      aborted = true;
      error_message = _("No primary data path.");
      return;
    }

    auto dev = FindDeviceByName(target_device);
    if (!dev) {
      aborted = true;
      StaticString<64> message;
      FormatDeviceNotFound(message, N_("Target"));
      error_message = message;
      return;
    }

    try {
      files_in_use = CollectFilesInUse(primary);
      const ArchiveExcludePathFn exclude = [this](std::string_view name){
        return IsBackupExcludedPath(name) ||
          std::find(files_in_use.begin(), files_in_use.end(),
                    name) != files_in_use.end();
      };

      auto writer = dev->OpenWrite(Path(tar_name.c_str()), true);

      if (!CreateBackup(primary, *writer, exclude, env,
                        created_files, error_message)) {
        aborted = true;
        return;
      }

      writer->Commit();
    } catch (const std::exception &e) {
      aborted = true;
      error_message = e.what();
    }
  }
};

// Restore job: extracts selected zip into primary data path (excludes patterns)
struct RestoreJob final : public Job {
  AllocatedPath device_path;
  AllocatedPath tar_name;

  /** where the files from the backup were put */
  std::vector<AllocatedPath> restored_paths;

  /** where the files that could not be restored should have gone */
  std::vector<AllocatedPath> failed_paths;

  bool aborted{false};
  std::string error_message;

  RestoreJob(Path device, Path name) noexcept
    : device_path(device), tar_name(name) {}

  void Run(OperationEnvironment &env) override {
    env.SetText(_("Restoring backup"));

    AllocatedPath primary = GetPrimaryDataPath();
    if (primary == nullptr) {
      aborted = true;
      error_message = _("No primary data path.");
      return;
    }

    auto dev = FindDeviceByName(device_path);
    if (!dev) {
      aborted = true;
      StaticString<64> message;
      FormatDeviceNotFound(message, NC_("Setting", "Source"));
      error_message = message;
      return;
    }

    try {
      auto reader = dev->OpenRead(tar_name);

      if (!RestoreBackup(*reader, primary, IsBackupExcludedPath, env,
                         restored_paths, failed_paths, error_message))
        aborted = true;
    } catch (const std::exception &e) {
      aborted = true;
      error_message = e.what();
    }
  }
};

/**
 * A profile from before the split loses against the newer files
 * named like it.  Offer to delete those.
 */
static void
OfferToDropStoreFilesOverRestoredProfiles(
  const std::vector<AllocatedPath> &restored,
  const std::vector<AllocatedPath> &failed) noexcept
{
  /* one that could not be restored is the backup's, too: what is
     there now is all that is left of it */
  std::vector<AllocatedPath> in_backup;
  for (const auto *list : {&restored, &failed})
    for (const auto &path : *list)
      in_backup.emplace_back(Path(path));

  std::vector<AllocatedPath> over;
  const char *profile_suffix = GetFileTypeSuffix(FileType::PROFILE);
  for (const auto &path : restored)
    if (path.EndsWithIgnoreCase(profile_suffix))
      for (auto &i : Profile::FindStoreFilesOverRestoredProfile(path,
                                                                in_backup))
        over.push_back(std::move(i));

  if (over.empty())
    return;

  std::string message =
    _("The backup holds complete profiles from an older version, and "
      "these newer files would override them. Delete these files, and "
      "the settings they hold now, so that the backup's settings apply?");
  message += "\n";
  for (const auto &path : over) {
    message += "\n";
    message += path.GetBase().c_str();
  }

  if (ShowMessageBox(message.c_str(), C_("Button", "Restore"),
                     MB_YESNO | MB_ICONWARNING) != IDYES)
    return;

  std::string undeleted;
  for (const auto &path : over) {
    if (!File::Delete(path)) {
      undeleted += "\n";
      undeleted += path.c_str();
    }
  }

  if (!undeleted.empty())
    ShowMessageBox((std::string(_("Could not delete file:")) +
                    "\n" + undeleted).c_str(),
                   C_("Button", "Restore"), MB_OK | MB_ICONERROR);
}

static void
RunRestoreJob(Path device_root, Path tar_name)
{
  if (CommonInterface::Calculated().flight.flying) {
    /* overwriting the data files under a flying program helps nobody */
    ShowMessageBox(_("Not available while flying."),
                   C_("Button", "Restore"), MB_OK | MB_ICONWARNING);
    return;
  }

  int rr = ShowMessageBox(_("Restoring will overwrite existing data. Continue?"),
                          C_("Button", "Restore"), MB_YESNO, IDNO);
  if (rr != IDYES)
    return;

  /* from the start: timers keep running while the job replaces the
     files, and a cancelled or failed restore has put some back, too;
     nothing in memory may be written over them */
  Profile::StopSaving();

  RestoreJob job(device_root, tar_name);
  const bool finished =
    JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
              _("Restoring backup"), job, true);

  /* a restore before this one waits for the restart, too */
  static bool restart_needed = false;
  const bool any_restored = !job.restored_paths.empty();
  restart_needed |= any_restored;
  if (!any_restored) {
    if (!restart_needed)
      Profile::ResumeSaving();
    if (!finished)
      return;
  }

  /* only a restore that has read the whole archive tells which files
     the backup did not have */
  if (finished && !job.aborted)
    OfferToDropStoreFilesOverRestoredProfiles(job.restored_paths,
                                              job.failed_paths);

  if (job.aborted || !finished) {
    std::string fullmsg = std::string(_("Restore failed.")) +
      "\n\n" + job.error_message;
    if (any_restored) {
      fullmsg += "\n\n";
      fullmsg += _("Restart XCSoar to apply restored settings.");
    }

    ShowMessageBox(fullmsg.c_str(), C_("Button", "Restore"), MB_OK | MB_ICONERROR);
  } else if (!job.failed_paths.empty()) {
    StaticString<256> msg;
    msg.Format(_("Restore finished with %u failed files. Restart XCSoar to apply restored settings."),
               unsigned(job.failed_paths.size()));
    ShowMessageBox(msg, C_("Button", "Restore"), MB_OK | MB_ICONINFORMATION);
  } else {
    ShowMessageBox(_("Restore complete. Restart XCSoar to apply restored settings."),
                   C_("Button", "Restore"), MB_OK | MB_ICONINFORMATION);
  }
}

struct BackupContainer : public PropertyWidgetContainer {
  struct BackupItem {
    AllocatedPath path;
    std::string display_name;
    std::string size;
    std::string date;
  };

  struct BackupListWidget final : public ListWidget {
    const std::vector<BackupItem> &items;
    TwoTextRowsRenderer row_renderer;

    explicit BackupListWidget(const std::vector<BackupItem> &_items) noexcept
      : items(_items) {}

    void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override {
      ListWidget::Prepare(parent, rc);

      const DialogLook &look = UIGlobals::GetDialogLook();
      CreateList(parent, look, rc,
                 row_renderer.CalculateLayout(*look.list.font_bold,
                                              look.small_font));
    }

    void RefreshItems() noexcept {
      auto &list = GetList();
      const unsigned old = list.GetCursorIndex();
      list.SetLength(items.size());
      if (items.empty())
        return;

      list.SetCursorIndex(old < items.size() ? old : 0);
    }

    unsigned GetSelectedIndex() const noexcept {
      return GetList().GetCursorIndex();
    }

    unsigned OnListResized() noexcept override {
      const DialogLook &look = UIGlobals::GetDialogLook();
      return row_renderer.CalculateLayout(*look.list.font_bold,
                                          look.small_font);
    }

    void OnPaintItem(Canvas &canvas, const PixelRect rc,
                     unsigned idx) noexcept override {
      if (idx >= items.size())
        return;

      const auto &item = items[idx];
      row_renderer.DrawFirstRow(canvas, rc, item.display_name.c_str());
      row_renderer.DrawRightSecondRow(canvas, rc, item.size.c_str());
      row_renderer.DrawSecondRow(canvas, rc, item.date.c_str());
    }
  };

  std::unique_ptr<BackupListWidget> backup_list;
  AllocatedPath target_device_path;
  std::vector<BackupItem> available_backups;

  BackupContainer()
    : PropertyWidgetContainer(_("Target")),
      backup_list(std::make_unique<BackupListWidget>(available_backups))
  {}

  Widget &GetContentWidget() noexcept override { return *backup_list; }
  const Widget &GetContentWidget() const noexcept override { return *backup_list; }

  void SetTarget(AllocatedPath path) noexcept {
    target_device_path = std::move(path);
    UpdateTargetCaption();
    RefreshBackups();
  }

  void RefreshBackups() noexcept {
    available_backups.clear();

    try {
    if (target_device_path != nullptr) {
      for (const auto &entry : EnumerateTarFiles(target_device_path)) {
        BackupItem item;

        item.path = AllocatedPath(entry.name.c_str());
        item.display_name = entry.name;

        auto meta = FileMetadataFormatter::FormatEntry(entry);
        item.size = meta.size.c_str();
        item.date = meta.last_modified.c_str();

        available_backups.emplace_back(std::move(item));
      }
    }
    } catch (...) {
    }

    std::sort(available_backups.begin(), available_backups.end(),
              [](const auto &a, const auto &b) {
                return std::string_view{a.path.GetBase().c_str()} >
                       std::string_view{b.path.GetBase().c_str()};
              });

    if (backup_list)
      backup_list->RefreshItems();
  }

  bool GetSelectedBackup(AllocatedPath &out) const noexcept {
    if (backup_list == nullptr || available_backups.empty())
      return false;

    const unsigned selected = backup_list->GetSelectedIndex();
    if (selected >= available_backups.size())
      return false;

    out = Path(available_backups[selected].path);
    return out != nullptr;
  }

  void RemoveSelectedBackup() noexcept {
    if (backup_list == nullptr || available_backups.empty())
      return;

    const unsigned selected = backup_list->GetSelectedIndex();
    if (selected >= available_backups.size())
      return;

    available_backups.erase(available_backups.begin() + selected);
    backup_list->RefreshItems();
  }

  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override {
    PropertyWidgetContainer::Prepare(parent, rc);
    UpdateTargetCaption();
    RefreshBackups();
  }

  void Unprepare() noexcept override {
    PropertyWidgetContainer::Unprepare();
    available_backups.clear();
  }

  void UpdateTargetCaption() noexcept {
    if (target_device_path == nullptr) {
      UpdatePropertyText(_("(none)"));
      return;
    }
    const std::string caption = FormatStorageCaption(target_device_path);
    UpdatePropertyText(caption.c_str());
  }
};

static void
ShowBackupManagerDialogWithTarget(const AllocatedPath &initial_target)
{
  const DialogLook &look = UIGlobals::GetDialogLook();

  WidgetDialog dialog(WidgetDialog::Full{}, UIGlobals::GetMainWindow(), look,
                      C_("Menu", "Backup manager"));
  auto container = std::make_unique<BackupContainer>();
  BackupContainer *container_ptr = container.get();

  // Set path only; Prepare() handles caption and list refresh.
  {
    if (initial_target != nullptr) {
      container_ptr->target_device_path = Path(initial_target);
    } else {
      const AllocatedPath &last = GetLastStorageTarget();
      if (last != nullptr)
        container_ptr->target_device_path = Path(last);
    }
  }

  dialog.AddButton(
    C_("Button", "Choose location"),
    [container_ptr]() {
      PickStorageLocationAndApply([container_ptr](AllocatedPath chosen) {
        container_ptr->SetTarget(std::move(chosen));
      });
    },
    SymbolRenderer::Icon::FOLDER);

  dialog.AddButton(C_("Button", "Create backup"), [container_ptr]() {
    if (CommonInterface::Calculated().flight.flying) {
      /* the loggers are writing, half the files would be left out -
         and nobody needs a backup right now up there */
      ShowMessageBox(_("Not available while flying."),
                     C_("Button", "Create backup"), MB_OK | MB_ICONWARNING);
      return;
    }

    if (container_ptr->target_device_path == nullptr) {
      ShowMessageBox(_("Select a target first."), C_("Button", "Create backup"), MB_OK | MB_ICONERROR);
      return;
    }

    // Auto-generate filename using date + time (seconds precision).
    const auto now = BrokenDateTime::NowLocal();
    const std::string filename = fmt::format(
      "xcsoar_backup_{:04d}{:02d}{:02d}_{:02d}{:02d}{:02d}.tar",
      now.year, now.month, now.day,
      now.hour, now.minute, now.second);

    unsigned created = 0;
    BackupJob job(container_ptr->target_device_path, filename, created);
    if (!JobDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(), _("Creating backup"), job, true))
      return;

    if (job.aborted) {
      const std::string fullmsg = std::string(_("Backup failed.")) +
        "\n\n" + job.error_message;
      ShowMessageBox(fullmsg.c_str(), C_("Button", "Create backup"), MB_OK | MB_ICONERROR);
    } else {
      container_ptr->RefreshBackups();

      if (!job.files_in_use.empty()) {
        /* the backup is there, but on purpose without the files the
           loggers are writing right now: say so, and which ones */
        std::string msg = _("Backup complete.");
        msg += "\n\n";
        msg += _("Left out, being written right now:");
        for (const auto &name : job.files_in_use) {
          msg += "\n";
          msg += name;
        }

        ShowMessageBox(msg.c_str(), C_("Button", "Create backup"),
                       MB_OK | MB_ICONINFORMATION);
      }
    }
  });

  dialog.AddButton(C_("Button", "Restore backup"), [container_ptr]() {
    if (container_ptr->target_device_path == nullptr) {
      ShowMessageBox(_("Select a target first."), C_("Button", "Restore backup"), MB_OK | MB_ICONERROR);
      return;
    }

    AllocatedPath selected;
    if (!container_ptr->GetSelectedBackup(selected)) {
      ShowMessageBox(_("No backup files found in selected location."), C_("Button", "Restore backup"),
                     MB_OK | MB_ICONINFORMATION);
      return;
    }

    RunRestoreJob(container_ptr->target_device_path, selected);
  });

  dialog.AddButton(C_("Button", "Delete backup"), [container_ptr]() {
    if (container_ptr->target_device_path == nullptr) {
      ShowMessageBox(_("Select a target first."), C_("Button", "Delete backup"), MB_OK | MB_ICONERROR);
      return;
    }

    AllocatedPath selected;
    if (!container_ptr->GetSelectedBackup(selected)) {
      ShowMessageBox(_("No backup files found in selected location."), C_("Button", "Delete backup"),
                     MB_OK | MB_ICONINFORMATION);
      return;
    }

    if (ShowMessageBox(_("Delete this backup?"),
                       C_("Button", "Delete backup"), MB_YESNO, IDNO) != IDYES)
      return;

    auto dev = FindDeviceByName(container_ptr->target_device_path);
    if (!dev) {
      StaticString<64> message;
      FormatDeviceNotFound(message, N_("Target"));
      ShowMessageBox(message, C_("Button", "Delete backup"), MB_OK | MB_ICONERROR);
      return;
    }

    container_ptr->RemoveSelectedBackup();

    std::thread([dev = std::move(dev),
                 path = AllocatedPath(std::move(selected))]() {
      dev->DeleteEntry(path);
    }).detach();
  });

  dialog.AddButton(C_("Button", "Back"), mrCancel);

  dialog.FinishPreliminary(std::move(container));
  dialog.EnableCursorSelection();
  dialog.ShowModal();
}

static void
ShowRestoreDialogWithSource(const AllocatedPath &initial_source)
{
  AllocatedPath source;
  if (initial_source != nullptr)
    source = Path(initial_source);
  else {
    source = PickStorageLocation();
    if (source == nullptr)
      return;
  }

  // Enumerate tar files in the selected source.
  const auto entries = EnumerateTarFiles(source);
  ComboList list;
  for (const auto &entry : entries) {
    list.Append(entry.name.c_str(), entry.name.c_str());
  }

  if (list.empty()) {
    ShowMessageBox(_("No backup files found in selected location."), C_("Button", "Restore"), MB_OK | MB_ICONINFORMATION);
    return;
  }

  int idx = ComboPicker(_("Select backup file"), list, nullptr, false);
  if (idx < 0)
    return;

  const ComboList::Item &item = list[idx];

  RunRestoreJob(source, Path(item.string_value.c_str()));
}

void ShowBackupManagerDialog()
{
  AllocatedPath chosen = PickStorageLocation();
  if (chosen == nullptr)
    return;

  ShowBackupManagerDialogWithTarget(chosen);
}

void ShowRestoreDialog()
{
  ShowRestoreDialogWithSource(AllocatedPath());
}
