// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "FileManager.hpp"
#include "EmptyDownloadList.hpp"
#include "WidgetDialog.hpp"
#include "Message.hpp"
#include "LogFile.hpp"
#include "UIGlobals.hpp"
#include "Look/DialogLook.hpp"
#include "Renderer/TextRowRenderer.hpp"
#include "Renderer/TwoTextRowsRenderer.hpp"
#include "Widget/ListWidget.hpp"
#include "Language/Language.hpp"
#include "LocalPath.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "Formatter/ByteSizeFormatter.hpp"
#include "Formatter/TimeFormatter.hpp"
#include "time/BrokenDateTime.hpp"
#include "net/http/Features.hpp"
#include "util/Macros.hpp"
#include "Repository/FileRepository.hpp"
#include "UtilsSettings.hpp"
#include "util/UTF8.hpp"

#ifdef HAVE_DOWNLOAD_MANAGER
#include "Repository/Glue.hpp"
#include "ListPicker.hpp"
#include "Form/Button.hpp"
#include "net/http/DownloadManager.hpp"
#include "ui/event/Notify.hpp"
#include "thread/Mutex.hxx"
#include "ui/event/PeriodicTimer.hpp"

#include <map>
#include <set>
#include <vector>
#endif

#include <cassert>

using std::string_view_literals::operator""sv;

[[gnu::pure]]
static AllocatedPath
LocalPathByType(const char *name, FileType type)
{
  if (name == nullptr)
    return nullptr;

  const AllocatedPath subdir = GetFileTypeDefaultDir(type);
  const AllocatedPath path = (subdir == nullptr) ?
                                    AllocatedPath(name) :
                                    AllocatedPath::Build(subdir, Path(name));
  return LocalPath(path);
}

static AllocatedPath
LocalPathByType(const AvailableFile &file)
{
  const char *name = file.GetName();

  return LocalPathByType(name, file.type);
}

#ifdef HAVE_DOWNLOAD_MANAGER

[[gnu::pure]]
static const AvailableFile *
FindRemoteFile(const FileRepository &repository, const char *name)
{
  return repository.FindByName(name);
}

[[gnu::pure]]
static bool
CanDownload(const FileRepository &repository, const char *name)
{
  return FindRemoteFile(repository, name) != nullptr;
}

static bool
UpdateAvailable(const FileRepository &repository, const char *name)
{
  const AvailableFile *remote_file = FindRemoteFile(repository, name);
  if (remote_file == nullptr)
    return false;

  return IsRemoteFileOutOfDate(*remote_file);
}
#endif

class ManagedFileListWidget
  : public ListWidget
#ifdef HAVE_DOWNLOAD_MANAGER
  , private Net::DownloadListener
#endif
{
  struct DownloadStatus {
    int64_t size, position;
  };

  struct FileItem {
    StaticString<64u> name;
    StaticString<32u> size;
    StaticString<32u> last_modified;
    StaticString<256u> description;
    FileType type = FileType::UNKNOWN;

    bool downloading, failed, out_of_date;

    DownloadStatus download_status;

    void Set(const char *_name, FileType _type, const char *_description,
             const DownloadStatus *_download_status, bool _failed,
             bool _out_of_date) {
      name = _name;
      type = _type;
      description = _description != nullptr ? _description : "";

      const auto path = LocalPathByType(name, type);

      if (File::Exists(path)) {
        FormatByteSize(size.buffer(), size.capacity(),
                       File::GetSize(path));
        FormatISO8601(last_modified.buffer(),
                      BrokenDateTime{File::GetLastModification(path)});
      } else {
        size.clear();
        last_modified.clear();
      }

      downloading = _download_status != nullptr;
      if (downloading)
        download_status = *_download_status;

      failed = _failed;

      out_of_date = _out_of_date;
    }
  };

  TwoTextRowsRenderer row_renderer;

#ifdef HAVE_DOWNLOAD_MANAGER
  Button *download_button, *add_button, *cancel_button, *update_button;

  /**
  * Whether at least one file is out of date.
  * Used to activate "Update All" button.
  */
  bool some_out_of_date;
#endif

  FileRepository repository;

#ifdef HAVE_DOWNLOAD_MANAGER
  /**
   * This mutex protects the attributes "downloads",
   * "completed", and "repository_modified".
   */
  mutable Mutex mutex;

  /**
   * The list of file names (base names) that are currently being
   * downloaded.
   */
  std::map<std::string, DownloadStatus, std::less<>> downloads;

  /** Relative paths whose download finished since the last UI hop. */
  std::vector<std::string> completed;

  /**
   * Each item in this set is a failed download.
   */
  std::set<std::string> failures;

  UI::PeriodicTimer refresh_download_timer{[this]{ OnTimer(); }};

  UI::Notify download_notify{[this]{ OnDownloadNotification(); }};

  /**
   * Was the repository file modified, and needs to be reloaded by
   * LoadRepositoryFile()?
   */
  bool repository_modified;

  /**
   * Has the repository file download failed?
   */
  bool repository_failed;
#endif

  TrivialArray<FileItem, 64u> items;

public:
  void CreateButtons(WidgetDialog &dialog) noexcept;

protected:
  [[gnu::pure]]
  bool IsDownloading(const char *name) const noexcept {
#ifdef HAVE_DOWNLOAD_MANAGER
    const std::lock_guard lock{mutex};
    return downloads.find(name) != downloads.end();
#else
    (void)name;
    return false;
#endif
  }

  [[gnu::pure]]
  bool IsDownloading(const AvailableFile &file) const noexcept {
    return IsDownloading(file.GetName());
  }

  bool IsDownloading(const char *name,
                     DownloadStatus &status_r) const noexcept {
#ifdef HAVE_DOWNLOAD_MANAGER
    const std::lock_guard lock{mutex};
    auto i = downloads.find(name);
    if (i == downloads.end())
      return false;

    status_r = i->second;
    return true;
#else
    (void)name;
    (void)status_r;
    return false;
#endif
  }

  bool IsDownloading(const AvailableFile &file,
                     DownloadStatus &status_r) const noexcept {
    return IsDownloading(file.GetName(), status_r);
  }

  [[gnu::pure]]
  bool HasFailed(const char *name) const noexcept {
#ifdef HAVE_DOWNLOAD_MANAGER
    const std::lock_guard lock{mutex};
    return failures.find(name) != failures.end();
#else
    (void)name;
    return false;
#endif
  }

  [[gnu::pure]]
  bool HasFailed(const AvailableFile &file) const noexcept {
    return HasFailed(file.GetName());
  }

  [[gnu::pure]]
  int FindItem(const char *name) const noexcept;

  void LoadRepositoryFile();
  void RefreshList();
  void UpdateButtons();

  void Download();
  void Add();
  void Cancel();
  void UpdateFiles();

#ifdef HAVE_DOWNLOAD_MANAGER
  void DownloadRemoteFile(const AvailableFile &remote_file);
#endif

public:
  /* virtual methods from class Widget */
  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;
  void Unprepare() noexcept override;

  /* virtual methods from class List::Handler */
  void OnPaintItem(Canvas &canvas, const PixelRect rc,
                   unsigned idx) noexcept override;
  unsigned OnListResized() noexcept override;
  void OnCursorMoved(unsigned index) noexcept override;

  /* virtual methods from ListCursorHandler */
  bool CanActivateItem(unsigned index) const noexcept override {
#ifdef HAVE_DOWNLOAD_MANAGER
    if (items.empty())
      return Net::DownloadManager::IsAvailable() && index == 0;
#endif
    return index < items.size();
  }

  void OnActivateItem(unsigned index) noexcept override;

#ifdef HAVE_DOWNLOAD_MANAGER
  void OnTimer();

  /* virtual methods from class Net::DownloadListener */
  void OnDownloadAdded(Path path_relative,
                       int64_t size, int64_t position) noexcept override;
  void OnDownloadComplete(Path path_relative) noexcept override;
  void OnDownloadError(Path path_relative,
                       std::exception_ptr error) noexcept override;

  void OnDownloadNotification() noexcept;
#endif
};

void
ManagedFileListWidget::Prepare(ContainerWindow &parent,
                               const PixelRect &rc) noexcept
{
  const DialogLook &look = UIGlobals::GetDialogLook();

  CreateList(parent, look, rc,
             row_renderer.CalculateLayout(*look.list.font_bold,
                                          look.small_font));

  LoadRepositoryFile();
  RefreshList();
  UpdateButtons();

#ifdef HAVE_DOWNLOAD_MANAGER
  if (Net::DownloadManager::IsAvailable()) {
    Net::DownloadManager::AddListener(*this);
    Net::DownloadManager::Enumerate(*this);

    EnqueueRepositoryDownload();
  }
#endif
}

void
ManagedFileListWidget::Unprepare() noexcept
{
#ifdef HAVE_DOWNLOAD_MANAGER
  if (Net::DownloadManager::IsAvailable())
    Net::DownloadManager::RemoveListener(*this);
#endif
}

int
ManagedFileListWidget::FindItem(const char *name) const noexcept
{
  for (auto i = items.begin(), end = items.end(); i != end; ++i)
    if (StringIsEqual(i->name, name))
      return std::distance(items.begin(), i);

  return -1;
}

void
ManagedFileListWidget::LoadRepositoryFile()
{
#ifdef HAVE_DOWNLOAD_MANAGER
  {
    const std::lock_guard lock{mutex};
    repository_modified = false;
    repository_failed = false;
  }
#endif

  repository.Clear();
  LoadAllRepositories(repository);
}

void
ManagedFileListWidget::RefreshList()
{
  items.clear();

#ifdef HAVE_DOWNLOAD_MANAGER
  some_out_of_date = false;
#endif

#ifdef HAVE_DOWNLOAD_MANAGER
  bool download_active = false;
#endif
  for (auto i = repository.begin(), end = repository.end(); i != end; ++i) {
    const auto &remote_file = *i;
    DownloadStatus download_status;
    const bool is_downloading = IsDownloading(remote_file, download_status);

    const AllocatedPath path = LocalPathByType(remote_file);

    const bool file_exists = File::Exists(path);

    if (path != nullptr && (is_downloading || file_exists)) {
#ifdef HAVE_DOWNLOAD_MANAGER
      download_active |= is_downloading;
#endif

      const Path base = path.GetBase();
      if (base == nullptr)
        continue;

      bool is_out_of_date = false;
      if (file_exists) {
        BrokenDate local_changed = BrokenDateTime{File::GetLastModification(path)};
        is_out_of_date = (local_changed < remote_file.update_date);

#ifdef HAVE_DOWNLOAD_MANAGER
        if (is_out_of_date)
          some_out_of_date = true;
#endif
      }

      items.append().Set(base.c_str(), i->type,
                         remote_file.GetDescription(),
                         is_downloading ? &download_status : nullptr,
                         HasFailed(remote_file), is_out_of_date);
    }
  }

  ListControl &list = GetList();
#ifdef HAVE_DOWNLOAD_MANAGER
  list.SetLength(items.empty() && Net::DownloadManager::IsAvailable()
                 ? size_t{1} : items.size());
#else
  list.SetLength(items.size());
#endif
  list.Invalidate();

#ifdef HAVE_DOWNLOAD_MANAGER
  if (download_active && !refresh_download_timer.IsActive())
    refresh_download_timer.Schedule(std::chrono::seconds(1));
#endif
}

void
ManagedFileListWidget::CreateButtons(WidgetDialog &dialog) noexcept
{
#ifdef HAVE_DOWNLOAD_MANAGER
  if (Net::DownloadManager::IsAvailable()) {
    download_button = dialog.AddButton(_("Update"), [this](){ Download(); });
    add_button = dialog.AddButton(C_("Button", "Add"), [this](){ Add(); });
    cancel_button = dialog.AddButton(_("Abort"), [this](){ Cancel(); });
    update_button = dialog.AddButton(_("Update all"), [this](){
      UpdateFiles();
    });
  }
#else
  (void)dialog;
#endif
}

void
ManagedFileListWidget::UpdateButtons()
{
#ifdef HAVE_DOWNLOAD_MANAGER
  if (Net::DownloadManager::IsAvailable()) {
    if (items.empty()) {
      download_button->SetEnabled(false);
      cancel_button->SetEnabled(false);
      update_button->SetEnabled(false);
      return;
    }

    const unsigned current = GetList().GetCursorIndex();

    download_button->SetEnabled(CanDownload(repository, items[current].name));
    cancel_button->SetEnabled(items[current].downloading);
    update_button->SetEnabled(some_out_of_date);
  }
#endif
}

void
ManagedFileListWidget::OnActivateItem(unsigned index) noexcept
{
  /* assert() is compiled out of a release build, so the parameter
     would otherwise be unused when DEBUG=n. */
  (void)index;

#ifdef HAVE_DOWNLOAD_MANAGER
  if (items.empty()) {
    assert(index == 0);
    Add();
  }
#endif
}

static void
DrawFileDescription(Canvas &canvas, const PixelRect rc,
                    const TwoTextRowsRenderer &renderer,
                    const char *description,
                    const char *right_text) noexcept
{
  canvas.Select(renderer.GetSecondFont());

  const int right_text_x =
    rc.right - renderer.GetX() - canvas.CalcTextWidth(right_text);
  int max_width = right_text_x - rc.left - 2 * renderer.GetX();
  if (max_width < 0)
    max_width = 0;

  StaticString<256> text{""};
  const char *p = description;
  while (*p != '\0') {
    const std::size_t sequence = SequenceLengthUTF8(p);
    if (sequence == 0 || text.length() + sequence >= text.capacity())
      break;

    const std::size_t old_length = text.length();
    text.append(std::string_view{p, sequence});
    if (canvas.CalcTextWidth(text.c_str()) > max_width) {
      text.Truncate(old_length);
      break;
    }

    p += sequence;
  }

  if (*p != '\0') {
    std::size_t characters = LengthUTF8(text.c_str());
    while (characters > 0) {
      const auto prefix_length =
        TruncateStringUTF8(std::string_view{text.c_str()}, --characters);
      text.Truncate(prefix_length);
      const std::size_t old_length = text.length();
      text += "…";
      if (canvas.CalcTextWidth(text.c_str()) <= max_width)
        break;

      text.Truncate(old_length);
    }
  }

  renderer.DrawSecondRow(canvas, rc, text.c_str());
}

void
ManagedFileListWidget::OnPaintItem(Canvas &canvas, const PixelRect rc,
                                   unsigned i) noexcept
{
#ifdef HAVE_DOWNLOAD_MANAGER
  if (items.empty() && Net::DownloadManager::IsAvailable()) {
    assert(i == 0);
    DrawEmptyDownloadHint(row_renderer, canvas, rc);
    return;
  }
#endif

  const FileItem &file = items[i];

  if (file.downloading) {
    row_renderer.DrawFirstRow(canvas, rc, file.name.c_str());

    StaticString<64> text;
    if (file.download_status.position < 0) {
      text = _("Queued");
    } else if (file.download_status.size > 0) {
      text.Format("%s (%u%%)", _("Downloading"),
                    unsigned(file.download_status.position * 100
                             / file.download_status.size));
    } else {
      char size[32];
      FormatByteSize(size, ARRAY_SIZE(size),
             static_cast<uint64_t>(file.download_status.position));
      text.Format("%s (%s)", _("Downloading"), size);
    }

    row_renderer.DrawRightFirstRow(canvas, rc, text);
  } else if (file.failed) {
    row_renderer.DrawFirstRow(canvas, rc, file.name.c_str());

    const char *text = _("Error");
    row_renderer.DrawRightFirstRow(canvas, rc, text);
  } else if (!file.description.empty()) {
    row_renderer.DrawFirstRow(canvas, rc, "");
    const int size_right =
      row_renderer.DrawRightFirstRow(canvas, rc, file.size.c_str());

    PixelRect name_rc = rc;
    name_rc.right = size_right;
    canvas.Select(row_renderer.GetFirstFont());
    canvas.DrawClippedText({rc.left + row_renderer.GetX(),
                            rc.top + row_renderer.GetFirstY()},
                           name_rc, file.name.c_str());
  } else {
    row_renderer.DrawFirstRow(canvas, rc, file.name.c_str());
  }

  const bool show_description = !file.description.empty() &&
                               !file.downloading && !file.failed;
  const char *second_row = show_description
    ? file.description.c_str() : file.size.c_str();
  const char *right_second = file.out_of_date
    ? _("Update available") : file.last_modified.c_str();
  if (show_description)
    DrawFileDescription(canvas, rc, row_renderer, second_row, right_second);
  else
    row_renderer.DrawSecondRow(canvas, rc, second_row);
  row_renderer.DrawRightSecondRow(canvas, rc, right_second);
}

unsigned
ManagedFileListWidget::OnListResized() noexcept
{
  const DialogLook &look = UIGlobals::GetDialogLook();
  return row_renderer.CalculateLayout(*look.list.font_bold,
                                      look.small_font);
}

void
ManagedFileListWidget::OnCursorMoved([[maybe_unused]] unsigned index) noexcept
{
  UpdateButtons();
}

void
ManagedFileListWidget::Download()
{
#ifdef HAVE_DOWNLOAD_MANAGER
  assert(Net::DownloadManager::IsAvailable());

  if (items.empty())
    return;

  const unsigned current = GetList().GetCursorIndex();
  assert(current < items.size());

  const FileItem &item = items[current];
  const AvailableFile *remote_file_p = FindRemoteFile(repository, item.name);
  if (remote_file_p == nullptr)
    return;

  const AvailableFile &remote_file = *remote_file_p;
  DownloadRemoteFile(remote_file);
#endif
}

#ifdef HAVE_DOWNLOAD_MANAGER

void
ManagedFileListWidget::DownloadRemoteFile(const AvailableFile &remote_file)
{
  assert(Net::DownloadManager::IsAvailable());
  EnqueueRemoteFileDownload(remote_file);
}


class AddFileListItemRenderer final : public ListItemRenderer {
  const std::vector<AvailableFile> &list;
  const DialogLook &look;

  TwoTextRowsRenderer row_renderer;

public:
  AddFileListItemRenderer(const std::vector<AvailableFile> &_list,
                          const DialogLook &_look)
    :list(_list), look(_look) {}

  unsigned CalculateLayout() noexcept {
    return row_renderer.CalculateLayout(*look.list.font_bold,
                                        look.small_font);
  }

  unsigned OnListResized() noexcept override {
    return CalculateLayout();
  }

  void OnPaintItem(Canvas &canvas, const PixelRect rc, unsigned i) noexcept override;
};

void
AddFileListItemRenderer::OnPaintItem(Canvas &canvas, const PixelRect rc,
                                     unsigned i) noexcept
{
  assert(i < list.size());

  const AvailableFile &file = list[i];

  if (file.GetName())
    row_renderer.DrawFirstRow(canvas, rc, file.GetName());

  if (file.GetDescription())
    row_renderer.DrawSecondRow(canvas, rc, file.GetDescription());

  if (file.update_date.IsPlausible()) {
    char string_buffer[21];
    FormatISO8601(string_buffer, file.update_date);
    row_renderer.DrawRightSecondRow(canvas, rc, string_buffer);
  }
}

#endif

void
ManagedFileListWidget::Add()
{
#ifdef HAVE_DOWNLOAD_MANAGER
  assert(Net::DownloadManager::IsAvailable());

  const DialogLook &look = UIGlobals::GetDialogLook();

  std::vector<AvailableFile> list;
  for (const auto &remote_file : repository) {
    std::string_view name = remote_file.GetName();
    if (IsDownloading(remote_file.GetName()))
      /* already downloading this file */
      continue;

    if (name.empty())
      continue;

    if (FindItem(name.data()) < 0)
      list.push_back(remote_file);
  }

  if (list.empty()) {
    /* Empty File Manager with no index yet: retry repository download
       (same as DownloadFilePicker's empty-list activate). */
    if (repository.begin() == repository.end())
      EnqueueRepositoryDownload(true);
    return;
  }

  AddFileListItemRenderer item_renderer(list, look);
  int i = ListPicker(_("Select a file"),
                     list.size(), 0,
                     item_renderer.CalculateLayout(),
                     item_renderer);
  if (i < 0)
    return;

  assert((unsigned)i < list.size());

  const AvailableFile &remote_file = list[i];

  DownloadRemoteFile(remote_file);
#endif
}

void
ManagedFileListWidget::UpdateFiles() {
#ifdef HAVE_DOWNLOAD_MANAGER
  assert(Net::DownloadManager::IsAvailable());

  for (const auto &file : items) {
    if (UpdateAvailable(repository, file.name)) {
      const AvailableFile *remote_file = FindRemoteFile(repository, file.name);

      if (remote_file != nullptr) {
        const auto relative_path = GetFileDownloadRelativePath(*remote_file);
        if (relative_path == nullptr)
          continue;

        Net::DownloadManager::Enqueue(remote_file->GetURI(),
                                      Path(relative_path.c_str()));
      }
    }
  }
#endif
}

void
ManagedFileListWidget::Cancel()
{
#ifdef HAVE_DOWNLOAD_MANAGER
  assert(Net::DownloadManager::IsAvailable());

  if (items.empty())
    return;

  const unsigned current = GetList().GetCursorIndex();
  assert(current < items.size());

  const FileItem &item = items[current];
  const AvailableFile *remote_file = FindRemoteFile(repository, item.name);
  if (remote_file != nullptr) {
    if (const auto relative_path = GetFileDownloadRelativePath(*remote_file);
        relative_path != nullptr) {
      Net::DownloadManager::Cancel(relative_path);
      return;
    }
  }

  Net::DownloadManager::Cancel(Path(item.name));
#endif
}

#ifdef HAVE_DOWNLOAD_MANAGER

void
ManagedFileListWidget::OnTimer()
{
  bool download_active;

  {
    const std::lock_guard lock{mutex};
    download_active = !downloads.empty();
  }

  if (download_active) {
    Net::DownloadManager::Enumerate(*this);
    RefreshList();
    UpdateButtons();
  } else
    refresh_download_timer.Cancel();
}

void
ManagedFileListWidget::OnDownloadAdded(Path path_relative,
                                       int64_t size, int64_t position) noexcept
{
  const auto name = path_relative.GetBase();
  if (name == nullptr || name.empty())
    return;

  {
    const std::lock_guard lock{mutex};
    downloads[name.c_str()] = DownloadStatus{size, position};
    failures.erase(name.c_str());
  }

  download_notify.SendNotification();
}

void
ManagedFileListWidget::OnDownloadComplete(Path path_relative) noexcept
{
  const auto name = path_relative.GetBase();
  if (name == nullptr || name.empty())
    return;

  {
    const std::lock_guard lock{mutex};

    downloads.erase(name.c_str());

    if (name.c_str() == "repository"sv) {
      repository_failed = false;
      repository_modified = true;
    } else if (IsUserRepositoryFile(name.c_str())) {
      repository_modified = true;
    } else
      completed.emplace_back(path_relative.c_str());
  }

  download_notify.SendNotification();
}

void
ManagedFileListWidget::OnDownloadError(Path path_relative,
                                       [[maybe_unused]] std::exception_ptr error) noexcept
{
  const auto name = path_relative.GetBase();
  if (name == nullptr || name.empty())
    return;

  {
    const std::lock_guard lock{mutex};

    downloads.erase(name.c_str());

    // TODO: store the error
    if (name.c_str() == "repository"sv) {
      repository_failed = true;
    } else
      failures.insert(name.c_str());
  }

  download_notify.SendNotification();
}

void
ManagedFileListWidget::OnDownloadNotification() noexcept
{
  bool repository_modified2, repository_failed2;
  std::vector<std::string> completed2;

  {
    const std::lock_guard lock{mutex};
    repository_modified2 = std::exchange(repository_modified, false);
    repository_failed2 = std::exchange(repository_failed, false);
    completed2.swap(completed);
  }

  if (!completed2.empty()) {
    try {
      ApplyConfiguredDataFiles(completed2);
    } catch (...) {
      LogError(std::current_exception(),
               "Failed to load downloaded file");
    }
  }

  if (repository_modified2)
    LoadRepositoryFile();

  RefreshList();
  UpdateButtons();

  if (repository_failed2)
    ShowMessageBox(_("Failed to download the repository index."),
                   _("Error"), MB_OK);
}

static void
ShowFileManager2()
{
  TWidgetDialog<ManagedFileListWidget>
    dialog(WidgetDialog::Full{}, UIGlobals::GetMainWindow(),
           UIGlobals::GetDialogLook(),
           _("File Manager"));
  dialog.SetWidget();
  dialog.GetWidget().CreateButtons(dialog);
  dialog.AddButton(_("Close"), mrOK);

  dialog.EnableCursorSelection();

  dialog.ShowModal();
}

#endif

void
ShowFileManager()
{
#ifdef HAVE_DOWNLOAD_MANAGER
  if (Net::DownloadManager::IsAvailable()) {
    ShowFileManager2();
    return;
  }
#endif

  const char *message =
    _("The file manager is not available on this device.");

  ShowMessageBox(message, _("File Manager"), MB_OK);
}
