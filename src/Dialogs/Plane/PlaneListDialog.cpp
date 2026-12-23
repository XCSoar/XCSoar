// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "PlaneDialogs.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/WidgetDialog.hpp"
#include "Widget/ListWidget.hpp"
#include "Form/Button.hpp"
#include "Renderer/TextButtonRenderer.hpp"
#include "Renderer/TwoTextRowsRenderer.hpp"
#include "Plane/Plane.hpp"
#include "Plane/PlaneGlue.hpp"
#include "Plane/PlaneFileGlue.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "LocalPath.hpp"
#include "Repository/FileType.hpp"
#include "Profile/Profile.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "UIGlobals.hpp"
#include "Look/DialogLook.hpp"
#include "Interface.hpp"
#include "ActionInterface.hpp"
#include "Language/Language.hpp"
#include "util/StringAPI.hxx"
#include "util/StringCompare.hxx"
#include "Components.hpp"
#include "BackendComponents.hpp"
#include "Device/MultipleDevices.hpp"
#include "Operation/MessageOperationEnvironment.hpp"

#include <algorithm>
#include <memory>
#include <vector>
#include <cassert>

/**
 * Width stays the larger of Activate and Deactivate, so changing the
 * caption when the cursor moves does not clip the label.
 */
class ActivateButtonRenderer final : public TextButtonRenderer {
public:
  using TextButtonRenderer::TextButtonRenderer;

  unsigned GetMinimumButtonWidth() const noexcept override {
    const ButtonLook &look = GetLook();
    const unsigned activate =
      TextButtonRenderer::GetMinimumButtonWidth(look, _("Activate"));
    const unsigned deactivate =
      TextButtonRenderer::GetMinimumButtonWidth(look, _("Deactivate"));
    return std::max(activate, deactivate);
  }
};

class PlaneListWidget final
  : public ListWidget {

  struct ListItem {
    StaticString<32> name;
    AllocatedPath path;

    ListItem(std::string_view _name, Path _path) noexcept
      :name(_name), path(_path) {}

    bool operator<(const ListItem &i2) const noexcept {
      return StringCollate(name, i2.name) < 0;
    }
  };

  class PlaneFileVisitor: public File::Visitor
  {
    std::vector<ListItem> &list;

  public:
    PlaneFileVisitor(std::vector<ListItem> &_list) noexcept:list(_list) {}

    void Visit(Path path, Path filename) override {
      std::string_view name{filename.c_str()};
      RemoveSuffix(name, std::string_view{".xcp"});

      list.emplace_back(name, path);
    }
  };

  WidgetDialog *form;
  Button *edit_button, *copy_button, *delete_button, *load_button;

  std::vector<ListItem> list;

  TwoTextRowsRenderer row_renderer;

public:
  void CreateButtons(WidgetDialog &dialog) noexcept;

private:
  void UpdateList() noexcept;
  bool IsActive(unsigned i) const noexcept;
  void UpdateActivateButton() noexcept;
  void OnActivePlaneChanged() noexcept;
  void LoadWithDialog(unsigned i) noexcept;

  void LoadClicked() noexcept;
  void DeactivateClicked() noexcept;
  void NewClicked() noexcept;
  void EditClicked(bool copy) noexcept;
  void DeleteClicked() noexcept;

public:
  /* virtual methods from class Widget */
  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;

protected:
  /* virtual methods from ListItemRenderer */
  void OnPaintItem(Canvas &canvas, const PixelRect rc,
                   unsigned idx) noexcept override;

  /* virtual methods from ListCursorHandler */
  bool CanActivateItem([[maybe_unused]] unsigned index) const noexcept override {
    return true;
  }

  void OnCursorMoved([[maybe_unused]] unsigned index) noexcept override {
    UpdateActivateButton();
  }

  void OnActivateItem(unsigned index) noexcept override;
};

[[gnu::pure]]
static bool
IsActivePath(Path path) noexcept
{
  return Profile::GetPathIsEqual("PlanePath", path);
}

void
PlaneListWidget::UpdateList() noexcept
{
  list.clear();

  PlaneFileVisitor pfv(list);
  VisitDataFiles(GetFileTypePatterns(FileType::PLANE), pfv);

  unsigned len = list.size();

  if (len > 0)
    std::sort(list.begin(), list.end());

  ListControl &list_control = GetList();
  list_control.SetLength(len);
  list_control.Invalidate();

  const bool empty = list.empty();
  load_button->SetEnabled(!empty);
  edit_button->SetEnabled(!empty);
  copy_button->SetEnabled(!empty);
  delete_button->SetEnabled(!empty);
  UpdateActivateButton();

  if (form != nullptr)
    form->ResyncButtonPanelSelection();
}

bool
PlaneListWidget::IsActive(unsigned i) const noexcept
{
  return i < list.size() && IsActivePath(list[i].path);
}

void
PlaneListWidget::UpdateActivateButton() noexcept
{
  const unsigned i = GetList().GetCursorIndex();
  load_button->SetCaption(IsActive(i) ? _("Deactivate") : _("Activate"));
}

void
PlaneListWidget::CreateButtons(WidgetDialog &dialog) noexcept
{
  form = &dialog;

  dialog.AddButton(_("New"), [this](){ NewClicked(); });
  edit_button = dialog.AddButton(_("Edit"), [this](){ EditClicked(false); });
  copy_button = dialog.AddButton(_("Copy"), [this](){ EditClicked(true); });
  delete_button = dialog.AddButton(C_("Button", "Delete"), [this](){ DeleteClicked(); });
  load_button = dialog.AddButton(
    std::make_unique<ActivateButtonRenderer>(dialog.GetButtonLook(),
                                             _("Activate")),
    [this](){ LoadClicked(); });
}

void
PlaneListWidget::Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept
{
  const DialogLook &look = UIGlobals::GetDialogLook();
  CreateList(parent, look, rc,
             row_renderer.CalculateLayout(*look.list.font_bold,
                                          look.small_font));
  UpdateList();
}

void
PlaneListWidget::OnPaintItem(Canvas &canvas, const PixelRect rc,
                             unsigned i) noexcept
{
  assert(i < list.size());

  if (IsActive(i)) {
    StaticString<256> buffer;
    buffer.Format("%s - %s", list[i].name.c_str(), _("Active"));
    row_renderer.DrawFirstRow(canvas, rc, buffer);
  } else
    row_renderer.DrawFirstRow(canvas, rc, list[i].name);

  Path path = list[i].path;
  if (auto relative_path = RelativePath(path); relative_path != nullptr)
    path = relative_path;

  row_renderer.DrawSecondRow(canvas, rc, path.c_str());
}

/**
 * Push the glide polar just loaded.  PutPolar sends only when polar
 * sync is Send, and it sends this plane's coefficients rather than
 * the curve cached from the vario.
 */
static void
SendLoadedPolar(const GlidePolar &polar) noexcept
{
  if (backend_components == nullptr ||
      backend_components->devices == nullptr)
    return;

  if (!polar.IsValid())
    return;

  MessageOperationEnvironment env;
  backend_components->devices->PutPolar(polar, env);
}

/**
 * Back to the startup state: no glider, MacCready, bugs and crew kept.
 */
static void
ClearPolar(GlidePolar &polar) noexcept
{
  const double crew = polar.GetCrewMass();
  polar = GlidePolar(polar.GetMC(), polar.GetBugs());
  polar.SetCrewMass(crew);
}

/**
 * @param edited_active true if this is the active plane after an edit,
 * false if it is another plane, even if that has replaced the file of
 * the active one
 */
static bool
LoadFile(Path path, bool edited_active) noexcept
{
  ComputerSettings &settings = CommonInterface::SetComputerSettings();

  const double previous_empty =
    settings.polar.glide_polar_task.GetEmptyMass();
  const double previous_mtow = settings.plane.max_takeoff_mass;

  if (!PlaneGlue::ReadFile(settings.plane, path))
    return false;

  const double new_empty = settings.plane.empty_mass;
  const bool empty_changed = previous_empty > new_empty + 0.1 ||
                             previous_empty < new_empty - 0.1;
  const double new_mtow = settings.plane.max_takeoff_mass;
  const bool mtow_changed = previous_mtow > new_mtow + 0.1 ||
                            previous_mtow < new_mtow - 0.1;

  Profile::SetPath("PlanePath", path);

  /* Before Synchronize, so SetEmptyMass still sees the previous mass
     and resends ballast only for a real change.  PutEmptyMass keeps
     the vario's curve and replaces the empty mass, which is right
     for an edit of this plane and wrong for a different glider. */
  if (edited_active && empty_changed)
    ActionInterface::SetEmptyMass(new_empty);

  /* After the empty mass, so this polar sentence keeps that change.
     Zero is not a weight the device should store. */
  if (new_mtow > 0 && (!edited_active || mtow_changed))
    ActionInterface::SetMaxTakeoffMass(new_mtow);

  /* Synchronize() keeps the polar if the plane has none, because it
     may have come from a device; it must not be the one of another
     plane */
  if (!edited_active && settings.plane.polar_shape.reference_mass <= 0)
    ClearPolar(settings.polar.glide_polar_task);

  if (!PlaneGlue::Synchronize(settings.plane, settings,
                              settings.polar.glide_polar_task))
    ShowMessageBox(_("The polar of this plane is invalid. "
                     "Check it in the plane setup."),
                   _("Polar"), MB_OK | MB_ICONWARNING);
  backend_components->SetTaskPolar(settings.polar);

  if (!edited_active)
    SendLoadedPolar(settings.polar.glide_polar_task);

  Profile::Save();

  return true;
}

/**
 * Load the active plane again after its file was written.
 */
static void
ReloadActive(Path path, bool edited_active) noexcept
{
  if (!LoadFile(path, edited_active))
    ShowMessageBox(_("Failed to load file."), _("Error"), MB_OK);
}

/**
 * Ask a question whose safe answer has the focus.
 */
static bool
Confirm(const char *text, const char *action) noexcept
{
  const MessageBoxButton buttons[] = {
    { action, IDOK },
    { _("Cancel"), IDCANCEL },
  };

  return ShowMessageBox(text, action, buttons, IDCANCEL) == IDOK;
}

/**
 * Show the new state in the list, which stays open so the pilot can
 * check the choice.
 */
void
PlaneListWidget::OnActivePlaneChanged() noexcept
{
  UpdateActivateButton();
  GetList().Invalidate();
  GetList().SetFocus();
}

void
PlaneListWidget::LoadWithDialog(unsigned i) noexcept
{
  assert(i < list.size());

  if (!LoadFile(list[i].path, false)) {
    const char *title = _("Error");
    StaticString<256> text;
    text.Format(_("Activating plane \"%s\" failed."),
                list[i].name.c_str());
    ShowMessageBox(text, title, MB_OK);
    return;
  }

  OnActivePlaneChanged();
}

inline void
PlaneListWidget::LoadClicked() noexcept
{
  OnActivateItem(GetList().GetCursorIndex());
}

inline void
PlaneListWidget::DeactivateClicked() noexcept
{
  if (!Confirm(_("Deactivate the current plane?"), _("Deactivate")))
    return;

  Profile::SetPath("PlanePath", nullptr);
  /* a pre-6.7 PolarInformation value would otherwise become the
     polar again at the next start, with no plane file */
  Profile::Remove(ProfileKeys::Polar);

  ComputerSettings &settings = CommonInterface::SetComputerSettings();
  settings.plane = {};
  ClearPolar(settings.polar.glide_polar_task);
  backend_components->SetTaskPolar(settings.polar);

  Profile::Save();
  OnActivePlaneChanged();
}

/**
 * Check whether the registration can be used as a file name, and show
 * an error if not.
 */
static bool
CheckRegistration(const char *registration) noexcept
{
  if (StringIsEmpty(registration)) {
    ShowMessageBox(_("Please enter the registration of the plane!"),
                   _("Error"), MB_OK);
    return false;
  }

  /* the registration is also the file name; reject the same characters
     on all platforms, because plane files are copied between devices */
  if (StringFindAny(registration, "/\\:*?\"<>|") != nullptr) {
    StaticString<256> text;
    text.Format(_("The registration must not contain these "
                  "characters: %s"),
                "/ \\ : * ? \" < > |");
    ShowMessageBox(text, _("Registration"), MB_OK);
    return false;
  }

  return true;
}

inline void
PlaneListWidget::NewClicked() noexcept
{
  Plane plane{};

  while (dlgPlaneDetailsShowModal(plane)) {
    if (!CheckRegistration(plane.registration))
      continue;

    StaticString<42> filename(plane.registration);
    filename += ".xcp";

    const auto path = LocalPath(AllocatedPath::Build(
      GetFileTypeDefaultDir(FileType::PLANE), filename));

    if (File::Exists(path)) {
      StaticString<256> tmp;
      tmp.Format(_("Plane \"%s\" already exists. "
                   "Overwrite it?"),
                   plane.registration.c_str());
      if (ShowMessageBox(tmp, _("Overwrite"), MB_YESNO, IDNO) != IDYES)
        continue;
    }

    try {
      PlaneGlue::WriteFile(plane, path);
    } catch (...) {
      ShowError(std::current_exception(), _("Failed to save file."));
      return;
    }

    /* this may have replaced the file of the active plane */
    if (IsActivePath(path))
      ReloadActive(path, false);

    UpdateList();
    break;
  }
}

void
PlaneListWidget::EditClicked(bool copy) noexcept
{
  assert(GetList().GetCursorIndex() < list.size());

  const unsigned index = GetList().GetCursorIndex();
  const Path old_path = list[index].path;

  Plane plane;
  try {
    if (!PlaneGlue::ReadPartialFile(plane, old_path))
      ShowMessageBox(_("The polar of this plane is invalid. "
                       "Check it in the plane setup."),
                     _("Polar"), MB_OK | MB_ICONWARNING);
  } catch (...) {
    ShowError(std::current_exception(), _("Failed to load file."));
    return;
  }

  while (dlgPlaneDetailsShowModal(plane)) {
    if (!CheckRegistration(plane.registration))
      continue;

    StaticString<42> filename(plane.registration);
    filename += ".xcp";

    const auto path = AllocatedPath::Build(old_path.GetParent(),
                                           filename);

    if (copy || path != old_path) {
      if (File::Exists(path)) {
        StaticString<256> tmp;
        tmp.Format(_("Plane \"%s\" already exists. "
                     "Overwrite it?"),
                     plane.registration.c_str());
        if (ShowMessageBox(tmp, _("Overwrite"), MB_YESNO, IDNO) != IDYES)
          continue;
      }

      try {
        /* save under the old name and rename afterwards, instead of
           deleting the old file: on a case-insensitive file system,
           both paths may be the same file */
        PlaneGlue::WriteFile(plane, copy ? Path(path) : old_path);
      } catch (...) {
        ShowError(std::current_exception(), _("Failed to save file."));
        return;
      }

      const bool was_active = !copy && IsActivePath(old_path);
      Path saved_path = path;

      if (!copy) {
        try {
          PlaneGlue::RenameFile(old_path, path);
        } catch (...) {
          /* the changes are saved, only under the old name */
          ShowError(std::current_exception(), _("Rename failed."));
          saved_path = old_path;
        }
      }

      /* this may also have replaced the file of the active plane */
      if (was_active || IsActivePath(saved_path))
        ReloadActive(saved_path, was_active);
    } else {
      try {
        PlaneGlue::WriteFile(plane, old_path);
      } catch (...) {
        ShowError(std::current_exception(), _("Failed to save file."));
        return;
      }

      if (IsActivePath(old_path))
        ReloadActive(old_path, true);
    }

    UpdateList();
    break;
  }
}

inline void
PlaneListWidget::DeleteClicked() noexcept
{
  assert(GetList().GetCursorIndex() < list.size());

  StaticString<256> tmp;
  tmp.Format(_("Delete plane \"%s\"?"),
             list[GetList().GetCursorIndex()].name.c_str());
  if (ShowMessageBox(tmp, C_("Button", "Delete"), MB_YESNO, IDNO) != IDYES)
    return;

  File::Delete(list[GetList().GetCursorIndex()].path);
  UpdateList();
}

void
PlaneListWidget::OnActivateItem(unsigned i) noexcept
{
  assert(i < list.size());

  if (IsActive(i)) {
    DeactivateClicked();
    return;
  }

  /* another plane changes the final glide, so ask unless XCSoar knows
     that the aircraft is on the ground; without a position fix,
     on_ground keeps its last value */
  if (!CommonInterface::Basic().location_available ||
      !CommonInterface::Calculated().flight.on_ground) {
    StaticString<256> tmp;
    tmp.Format(_("Activate plane \"%s\"?"),
               list[i].name.c_str());

    if (!Confirm(tmp, _("Activate")))
      return;
  }

  LoadWithDialog(i);
}

void
dlgPlanesShowModal() noexcept
{
  TWidgetDialog<PlaneListWidget>
    dialog(WidgetDialog::Full{}, UIGlobals::GetMainWindow(),
           UIGlobals::GetDialogLook(),
           _("Planes"));
  dialog.SetWidget();
  dialog.GetWidget().CreateButtons(dialog);
  dialog.AddButton(_("Close"), mrOK);
  /* Like Alternates: list cursor picks the plane; Left/Right arm an
     action (New/Edit/…); Enter runs it. */
  dialog.EnableCursorSelection();

  dialog.ShowModal();
}
