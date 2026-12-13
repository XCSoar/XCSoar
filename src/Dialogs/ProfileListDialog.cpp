// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ProfileListDialog.hpp"
#include "ProfilePasswordDialog.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/TextEntry.hpp"
#include "Dialogs/WidgetDialog.hpp"
#include "Widget/TextListWidget.hpp"
#include "Form/Button.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "LocalPath.hpp"
#include "DeviceFile.hpp"
#include "Profile/Map.hpp"
#include "Profile/File.hpp"
#include "Profile/Profile.hpp"
#include "UIGlobals.hpp"
#include "Language/Language.hpp"
#include "util/StaticString.hxx"

#include <string>
#include <vector>
#include <cassert>

class ProfileListWidget final
  : public TextListWidget {

  struct ListItem {
    StaticString<32> name;
    AllocatedPath path;

    ListItem(const char *_name, Path _path)
      :name(_name), path(_path) {}

    bool operator<(const ListItem &i2) const {
      return StringCollate(name, i2.name) < 0;
    }
  };

  class ProfileFileVisitor: public File::Visitor
  {
    std::vector<ListItem> &list;

  public:
    ProfileFileVisitor(std::vector<ListItem> &_list):list(_list) {}

    void Visit(Path path, Path filename) override {
      if (DeviceFile::IsLegacyFile(path))
        return;

      /* all files of a list have the same suffix; do not show it */
      const char *suffix = filename.GetSuffix();
      const std::string name = suffix != nullptr
        ? std::string(filename.c_str(), suffix)
        : std::string(filename.c_str());
      list.emplace_back(name.c_str(), path);
    }
  };

  const FileType type;
  const bool select;

  WndForm *form;

  Button *password_button = nullptr;
  Button *copy_button, *delete_button;

  std::vector<ListItem> list;

public:
  ProfileListWidget(FileType _type, bool _select)
    :type(_type), select(_select) {}

  void CreateButtons(WidgetDialog &dialog);

  [[gnu::pure]]
  Path GetSelectedPath() const {
    if (list.empty())
      return nullptr;

    return list[GetList().GetCursorIndex()].path;
  }

  void SelectPath(Path path);

private:
  void UpdateList();

  [[gnu::pure]]
  int FindPath(Path path) const;

  /**
   * Ask for the name of a new file and return its path, or nullptr
   * if the user has cancelled.
   */
  AllocatedPath AskNewPath();

  void NewClicked();
  void PasswordClicked();
  void CopyClicked();
  void DeleteClicked();

public:
  /* virtual methods from class Widget */
  void Prepare(ContainerWindow &parent,
               const PixelRect &rc) noexcept override;

protected:
  /* virtual methods from TextListWidget */
  const char *GetRowText(unsigned i) const noexcept override {
    return list[i].name;
  }

  /* virtual methods from ListCursorHandler */
  bool CanActivateItem([[maybe_unused]] unsigned index) const noexcept override {
    return select;
  }

  void OnActivateItem([[maybe_unused]] unsigned index) noexcept override {
    form->SetModalResult(mrOK);
  }
};

void
ProfileListWidget::UpdateList()
{
  list.clear();

  ProfileFileVisitor pfv(list);
  VisitDataFiles(GetFileTypePatterns(type), pfv);

  unsigned len = list.size();

  if (len > 0)
    std::sort(list.begin(), list.end());

  ListControl &list_control = GetList();
  list_control.SetLength(len);
  list_control.Invalidate();

  const bool empty = list.empty();
  if (password_button != nullptr)
    password_button->SetEnabled(!empty);
  copy_button->SetEnabled(!empty);
  delete_button->SetEnabled(!empty);
}

int
ProfileListWidget::FindPath(Path path) const
{
  for (unsigned n = list.size(), i = 0u; i < n; ++i)
    if (path == list[i].path)
      return i;

  return -1;
}

void
ProfileListWidget::SelectPath(Path path)
{
  auto i = FindPath(path);
  if (i >= 0)
    GetList().SetCursorIndex(i);
}

void
ProfileListWidget::CreateButtons(WidgetDialog &dialog)
{
  form = &dialog;

  dialog.AddButton(_("New"), [this](){ NewClicked(); });
  if (type == FileType::PROFILE)
    password_button = dialog.AddButton(_("Password"), [this](){
      PasswordClicked();
    });
  copy_button = dialog.AddButton(_("Copy"), [this](){ CopyClicked(); });
  delete_button = dialog.AddButton(C_("Button", "Delete"), [this](){ DeleteClicked(); });
}

void
ProfileListWidget::Prepare(ContainerWindow &parent,
                           const PixelRect &rc) noexcept
{
  TextListWidget::Prepare(parent, rc);
  UpdateList();
}

static const char *
GetNamePrompt(FileType type) noexcept
{
  switch (type) {
  case FileType::PILOT:
    return _("Pilot name");

  case FileType::PROFILE:
    return _("Profile name");

  default:
    return _("Name");
  }
}

AllocatedPath
ProfileListWidget::AskNewPath()
{
  StaticString<64> name;
  name.clear();
  if (!TextEntryDialog(name, GetNamePrompt(type)) || name.empty())
    return nullptr;

  StaticString<80> filename;
  filename = name;
  filename += GetFileTypeSuffix(type);
  if (!Path(filename).IsValidFilename() ||
      !Path(filename).IsBase())
    /* a name, not a path: the file would not be found again */
    return nullptr;

  return LocalPath(AllocatedPath::Build(GetFileTypeDefaultDir(type),
                                        filename));
}

inline void
ProfileListWidget::NewClicked()
{
  const auto path = AskNewPath();
  if (path == nullptr)
    return;

  if (const auto parent = path.GetParent(); parent != nullptr)
    Directory::CreateRecursive(parent);

  if (!File::CreateExclusive(path)) {
    ShowMessageBox(path.GetBase().c_str(), _("File exists already."),
                   MB_OK|MB_ICONEXCLAMATION);
    return;
  }

  UpdateList();
  SelectPath(path);
}

inline void
ProfileListWidget::PasswordClicked()
{
  assert(GetList().GetCursorIndex() < list.size());

  const auto &item = list[GetList().GetCursorIndex()];

  ProfileMap data;

  try {
    Profile::LoadFile(data, item.path);
  } catch (...) {
    ShowError(std::current_exception(), _("Failed to load file."));
    return;
  }

  if (!CheckProfilePasswordResult(CheckProfilePassword(data)) ||
      !SetProfilePasswordDialog(data))
    return;

  try {
    Profile::SaveFile(data, item.path);
  } catch (...) {
    ShowError(std::current_exception(), _("Failed to save file."));
    return;
  }
}

inline void
ProfileListWidget::CopyClicked()
{
  assert(GetList().GetCursorIndex() < list.size());

  const auto &item = list[GetList().GetCursorIndex()];
  const Path old_path = item.path;

  ProfileMap data;

  try {
    Profile::LoadFile(data, old_path);
  } catch (...) {
    ShowError(std::current_exception(), _("Failed to load file."));
    return;
  }

  if (!CheckProfilePasswordResult(CheckProfilePassword(data)))
    return;

  const auto new_path = AskNewPath();
  if (new_path == nullptr)
    return;

  if (File::ExistsAny(new_path)) {
    ShowMessageBox(new_path.GetBase().c_str(), _("File exists already."),
                   MB_OK|MB_ICONEXCLAMATION);
    return;
  }

  try {
    Profile::SaveFile(data, new_path);
  } catch (...) {
    ShowError(std::current_exception(), _("Failed to save file."));
    return;
  }

  UpdateList();
  SelectPath(new_path);
}

static bool
ConfirmDeleteProfile(const char *name)
{
  StaticString<256> tmp;
  tmp.Format(_("Delete \"%s\"?"), name);
  return ShowMessageBox(tmp, C_("Button", "Delete"), MB_YESNO, IDNO) == IDYES;
}

inline void
ProfileListWidget::DeleteClicked()
{
  assert(GetList().GetCursorIndex() < list.size());

  const auto &item = list[GetList().GetCursorIndex()];

  if (Profile::IsFileInUse(item.path)) {
    /* the next save would write it again */
    ShowMessageBox(_("This file is in use."), item.name,
                   MB_OK|MB_ICONEXCLAMATION);
    return;
  }

  try {
    const auto password_result = CheckProfileFilePassword(item.path);
    switch (password_result) {
    case ProfilePasswordResult::UNPROTECTED:
      if (!ConfirmDeleteProfile(item.name))
        return;

      break;

    case ProfilePasswordResult::MATCH:
      break;

    case ProfilePasswordResult::MISMATCH:
    case ProfilePasswordResult::CANCEL:
      CheckProfilePasswordResult(password_result);
      return;
    }
  } catch (...) {
    ShowError(std::current_exception(), _("Password"));
    return;
  }

  File::Delete(item.path);
  UpdateList();
}

static const char *
GetListCaption(FileType type) noexcept
{
  switch (type) {
  case FileType::PILOT:
    return _("Pilots");

  case FileType::REGION:
    return _("Regions");

  case FileType::DEVICE:
    return _("Devices");

  default:
    return _("Profiles");
  }
}

void
ProfileListDialog(FileType type)
{
  TWidgetDialog<ProfileListWidget>
    dialog(WidgetDialog::Full{}, UIGlobals::GetMainWindow(),
           UIGlobals::GetDialogLook(), GetListCaption(type));
  dialog.SetWidget(type, false);
  dialog.GetWidget().CreateButtons(dialog);

  dialog.AddButton(_("Close"), mrOK);
  dialog.EnableCursorSelection();

  dialog.ShowModal();
}

AllocatedPath
SelectProfileDialog(Path selected_path, FileType type)
{
  TWidgetDialog<ProfileListWidget>
    dialog(WidgetDialog::Full{}, UIGlobals::GetMainWindow(),
           UIGlobals::GetDialogLook(),
           type == FileType::PROFILE
           ? _("Select profile")
           : GetListCaption(type));
  dialog.SetWidget(type, true);
  dialog.AddButton(_("Select"), mrOK);
  dialog.GetWidget().CreateButtons(dialog);
  dialog.AddButton(_("Cancel"), mrCancel);
  dialog.EnableCursorSelection();

  if (selected_path != nullptr) {
    dialog.PrepareWidget();
    dialog.GetWidget().SelectPath(selected_path);
  }

  auto result = dialog.ShowModal();

  return result == mrOK
    ? dialog.GetWidget().GetSelectedPath()
    : nullptr;
}
