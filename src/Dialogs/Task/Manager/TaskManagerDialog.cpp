// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Internal.hpp"
#include "TaskMapButtonRenderer.hpp"
#include "TaskEditPanel.hpp"
#include "TaskPropertiesPanel.hpp"
#include "TaskMiscPanel.hpp"
#include "WeGlidePanel.hpp"
#include "SoaringScoringTasksPanel.hpp"
#include "TaskClosePanel.hpp"
#include "../TaskDialogs.hpp"
#include "UIGlobals.hpp"
#include "Look/IconLook.hpp"
#include "Look/MapLook.hpp"
#include "Look/DialogLook.hpp"
#include "Dialogs/WidgetDialog.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/Error.hpp"
#include "Screen/Layout.hpp"
#include "ui/event/KeyCode.hpp"
#include "ui/window/SingleWindow.hpp"
#include "Components.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "Task/ValidationErrorStrings.hpp"
#include "Engine/Task/Ordered/OrderedTask.hpp"
#include "Engine/Task/Factory/AbstractTaskFactory.hpp"
#include "Engine/Waypoint/Waypoints.hpp"
#include "Protection.hpp"
#include "Widget/ButtonWidget.hpp"
#include "Widget/TabWidget.hpp"
#include "Widget/VScrollWidget.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "BackendComponents.hpp"
#include "DataComponents.hpp"
#include "net/http/Features.hpp"
#ifdef HAVE_HTTP
#include "net/client/SoaringScoring/Account.hpp"
#endif

/**
 * The task manager currently on screen, or nullptr.  A received task
 * is handed to this one instead of opening a second task manager on
 * top of it; see TaskManagerReceiveTask().
 */
static TaskManagerDialog *visible_dialog;

inline
TaskManagerDialog::TaskManagerDialog(WndForm &_dialog,
                                     std::unique_ptr<OrderedTask> &&_task) noexcept
    :TabWidget(Orientation::AUTO),
     dialog(_dialog),
     task(std::move(_task))
{
  visible_dialog = this;
}

TaskManagerDialog::~TaskManagerDialog() noexcept
{
  visible_dialog = nullptr;
}

void
TaskManagerDialog::ReceiveTask(std::unique_ptr<OrderedTask> _task) noexcept
{
  task = std::move(_task);
  modified = true;

  ResetTaskView();
  UpdateCaption();
  SwitchToEditTab();
}

bool
HasVisibleTaskManager() noexcept
{
  return visible_dialog != nullptr;
}

void
TaskManagerReceiveTask(std::unique_ptr<OrderedTask> task) noexcept
{
  assert(visible_dialog != nullptr);

  visible_dialog->ReceiveTask(std::move(task));
}

bool
TaskManagerDialog::KeyPress(unsigned key_code) noexcept
{
  if (TabWidget::KeyPress(key_code))
    return true;

  switch (key_code) {
  case KEY_ESCAPE:
    if (!modified)
      /* close the dialog immediately if nothing was modified */
      return false;

    if (GetCurrentIndex() != close_tab) {
      /* switch to "close" page instead of closing the dialog */
      SetCurrent(close_tab);
      SetFocus();
      return true;
    }

    return false;

  default:
    return false;
  }
}

void
TaskManagerDialog::OnPageFlipped() noexcept
{
  RestoreTaskView();
  UpdateCaption();
  TabWidget::OnPageFlipped();
}

void
TaskManagerDialog::Initialise(ContainerWindow &parent,
                              const PixelRect &rc) noexcept
{
  if (!task) {
    task = backend_components->protected_task_manager->TaskClone();
    modified = false;
  }

  /* create the controls */

  SetExtra(std::make_unique<ButtonWidget>(std::make_unique<TaskMapButtonRenderer>(UIGlobals::GetMapLook()),
                                          [this](){ TaskViewClicked(); }));

  TabWidget::Initialise(parent, rc);

  /* create pages */

  const MapLook &look = UIGlobals::GetMapLook();

  const bool enable_icons =
    CommonInterface::GetUISettings().dialog.tab_style
    == DialogSettings::TabStyle::Icon;
  const IconLook &icons = UIGlobals::GetIconLook();
  const auto *TurnPointIcon = enable_icons ? &icons.hBmpTabTask : nullptr;
  const auto *BrowseIcon = enable_icons ? &icons.hBmpTabWrench : nullptr;
  const auto *PropertiesIcon = enable_icons ? &icons.hBmpTabSettings : nullptr;

  AddTab(CreateTaskEditPanel(*this, look.task, look.airspace,
                             task, &modified),
         _("Turn Points"), TurnPointIcon);
  AddTab(std::make_unique<TaskMiscPanel>(*this, task, &modified),
         _("Manage"), BrowseIcon);
#ifdef HAVE_HTTP
  if (CommonInterface::GetComputerSettings().weglide.enabled) {
    const auto *WeGlideIcon = enable_icons ? &icons.hBmpTabWeGlide : nullptr;
    AddTab(std::make_unique<WeGlidePanel>(*this, task, &modified),
           "WeGlide", WeGlideIcon);
  }
  if (SoaringScoring::AccountConnected()) {
    const auto *SoaringScoringIcon =
      enable_icons ? &icons.hBmpTabSoaringScoring : nullptr;
    AddTab(CreateSoaringScoringTasksPanel(*this, task, &modified),
           "SoaringScoring", SoaringScoringIcon);
  }
#endif
  rules_tab = GetSize();
  AddTab(std::make_unique<VScrollWidget>(std::make_unique<TaskPropertiesPanel>(*this, task, &modified),
                                         GetLook()),
         _("Rules"), PropertiesIcon);
  close_tab = GetSize();
  AddTab(std::make_unique<TaskClosePanel>(*this, &modified,
                                          UIGlobals::GetDialogLook()),
         _("Close"));

  UpdateCaption();
}

void
TaskManagerDialog::Show(const PixelRect &rc) noexcept
{
  ResetTaskView();
  TabWidget::Show(rc);
}

void
TaskManagerDialog::UpdateCaption()
{
  StaticString<128> title;
  if (task->GetName().empty())
    title.Format("%s: %s", _("Task Manager"),
                 GetButtonCaption(GetCurrentIndex()));
  else
    title.Format("%s: %s - %s", _("Task Manager"),
                 task->GetName().c_str(),
                 GetButtonCaption(GetCurrentIndex()));
  dialog.SetCaption(title);
}

void
TaskManagerDialog::InvalidateTaskView()
{
  UpdateCaption();

  auto &task_view = (ButtonWidget &)GetExtra();
  auto &renderer = (TaskMapButtonRenderer &)task_view.GetRenderer();
  renderer.InvalidateBuffer();
  task_view.Invalidate();
}

void
TaskManagerDialog::ShowTaskView(const OrderedTask *_task)
{
  auto &task_view = (ButtonWidget &)GetExtra();
  auto &renderer = (TaskMapButtonRenderer &)task_view.GetRenderer();
  renderer.SetTask(_task);
  task_view.Invalidate();
}

void
TaskManagerDialog::SwitchToEditTab()
{
  SetCurrent(TurnpointTab);
  SetFocus();
}

void
TaskManagerDialog::SwitchToPropertiesPanel()
{
  SetCurrent(rules_tab);
  SetFocus();
}

bool
TaskManagerDialog::Commit()
{
  if (!modified)
    return true;

  modified |= task->GetFactory().CheckAddFinish();
  task->UpdateStatsGeometry();

  const auto errors = task->CheckTask();
  if (!task->TaskSize() || !IsError(errors)) {

    { // this must be done in thread lock because it potentially changes the
      // waypoints database
      ScopeSuspendAllThreads suspend;
      task->CheckDuplicateWaypoints(*data_components->waypoints);
      data_components->waypoints->Optimise();
    }

    backend_components->protected_task_manager->TaskCommit(*task);

    try {
      backend_components->protected_task_manager->TaskSaveDefault();
    } catch (...) {
      ShowError(std::current_exception(), _("Failed to save file."));
      return false;
    }

    modified = false;
    return true;
  }

  ShowMessageBox(getTaskValidationErrors(errors),
    _("Validation Errors"), MB_OK | MB_ICONEXCLAMATION);

  return (ShowMessageBox(_("Task not valid. Changes will be lost.\nContinue?"),
                      _("Task Manager"),
                      MB_YESNO | MB_ICONQUESTION, IDNO) == IDYES);
}

void
TaskManagerDialog::Revert()
{
  // create new task first to guarantee pointers are different
  task = backend_components->protected_task_manager->TaskClone();
  /**
   * \todo Having local pointers scattered about is an accident waiting to
   *       happen. Need a semantic that provides the authoritative pointer to
   *       the current task to all.
   */
  /**
   * Update our widget's ordered task because it is now out of date.
   */
  auto &task_view = (ButtonWidget &)GetExtra();
  auto &renderer = (TaskMapButtonRenderer &)task_view.GetRenderer();
  renderer.SetTask(task.get());
  modified = false;
}

void
dlgTaskManagerShowModal(std::unique_ptr<OrderedTask> task)
{
  if (!backend_components->protected_task_manager)
    return;

  const DialogLook &look = UIGlobals::GetDialogLook();
  TWidgetDialog<TaskManagerDialog>
    dialog(WidgetDialog::Full{}, UIGlobals::GetMainWindow(),
           look, _("Task Manager"));
  dialog.SetWidget(dialog, std::move(task));
  dialog.ShowModal();
}

void
dlgTaskManagerShowModal()
{
  dlgTaskManagerShowModal({});
}
