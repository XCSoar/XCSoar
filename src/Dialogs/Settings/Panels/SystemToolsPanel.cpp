// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SystemToolsPanel.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/ProcessDialog.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "LocalPath.hpp"
#include "LogFile.hpp"
#include "SystemTools.hpp"
#include "UIActions.hpp"
#include "UIGlobals.hpp"
#include "Widget/GroupedListWidget.hpp"

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

static std::string
GetSystemToolLanguage()
{
  const char *const value = std::getenv("LANGUAGE");
  if (value == nullptr)
    return {};

  std::string_view language{value};
  const auto separator = language.find_first_of("_:.-");
  if (separator != std::string_view::npos)
    language = language.substr(0, separator);

  return std::string{language};
}

static std::vector<SystemTools::InstalledTool>
LoadSystemTools() noexcept
try
{
  return SystemTools::LoadInstalled(GetSystemToolLanguage(),
                                    LocalPath("tools"));
}
catch (...)
{
  LogError(std::current_exception(), "Failed to select system-tool language");
  return {};
}

static bool
IsSupportedSystemTool(const SystemTools::InstalledTool &tool) noexcept
{
  if (tool.descriptor.mode == SystemTools::Mode::JOB)
    return true;

  return tool.descriptor.mode == SystemTools::Mode::EXCLUSIVE &&
    tool.origin == SystemTools::Origin::SYSTEM &&
    SystemTools::HasExclusiveHandoff();
}

bool
HasSystemTools() noexcept
{
  const auto tools = LoadSystemTools();
  return std::any_of(tools.begin(), tools.end(), IsSupportedSystemTool);
}

static bool
ConfirmSystemTool(const SystemTools::InstalledTool &tool)
{
  const MessageBoxButton buttons[]{
    {_("Start"), IDOK},
    {_("Back"), IDCANCEL},
  };
  return ShowMessageBox(tool.descriptor.instructions.c_str(),
                        tool.descriptor.name.c_str(), buttons,
                        IDCANCEL) == IDOK;
}

static void
RunSystemTool(const SystemTools::InstalledTool &tool) noexcept
try
{
  if (CommonInterface::Calculated().flight.flying) {
    ShowMessageBox(_("Not available while flying."),
                   tool.descriptor.name.c_str(), MB_OK | MB_ICONWARNING);
    return;
  }

  if (tool.descriptor.confirmation ==
      SystemTools::Confirmation::REQUIRED && !ConfirmSystemTool(tool))
    return;

  // The confirmation may have remained open until after take-off.
  if (CommonInterface::Calculated().flight.flying) {
    ShowMessageBox(_("Not available while flying."),
                   tool.descriptor.name.c_str(), MB_OK | MB_ICONWARNING);
    return;
  }

  if (tool.descriptor.mode == SystemTools::Mode::EXCLUSIVE) {
    if (!SystemTools::RequestExclusiveHandoff(tool.id)) {
      ShowMessageBox(_("Failed"), tool.descriptor.name.c_str(),
                     MB_OK | MB_ICONERROR);
      return;
    }

    UIActions::SignalShutdown(true);
    return;
  }

  const char *const argv[]{tool.executable.c_str(), nullptr};
  bool completed = false;
  RunProcessDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                   tool.descriptor.name.c_str(), argv,
                   [&completed](int) {
                     completed = true;
                     return 0;
                   },
                   tool.descriptor.description.c_str());

  if (!completed)
    ShowMessageBox(_("Cancelled"), tool.descriptor.name.c_str(), MB_OK);
}
catch (...)
{
  ShowError(std::current_exception(), tool.descriptor.name.c_str());
}

void
ShowPendingSystemToolResult() noexcept
try
{
  auto result = SystemTools::ConsumeExclusiveResult();
  if (!result)
    return;

  const auto tools = LoadSystemTools();
  const auto match = std::find_if(tools.begin(), tools.end(),
                                  [&result](const auto &tool) {
    return tool.id == result->id &&
      tool.origin == SystemTools::Origin::SYSTEM;
  });
  const char *const caption = match != tools.end()
    ? match->descriptor.name.c_str()
    : _("System Tools");

  while (!result->message.empty() &&
         (result->message.back() == '\n' || result->message.back() == '\r'))
    result->message.pop_back();
  if (!result->message.empty())
    result->message.append("\n\n");
  result->message.append(result->success ? _("Complete") : _("Failed"));

  ShowMessageBox(result->message.c_str(), caption,
                 MB_OK | (result->success ? MB_ICONINFORMATION
                                          : MB_ICONERROR));
}
catch (...)
{
  LogError(std::current_exception(),
           "Failed to display exclusive system-tool result");
}

class SystemToolsPanel final : public GroupedListWidget {
  std::vector<SystemTools::InstalledTool> tools = LoadSystemTools();

public:
  SystemToolsPanel() noexcept
    :GroupedListWidget(UIGlobals::GetDialogLook()) {}

  void Prepare(ContainerWindow &parent, const PixelRect &rc) noexcept override;
};

void
SystemToolsPanel::Prepare(ContainerWindow &parent,
                          const PixelRect &rc) noexcept
{
  std::erase_if(tools, [](const auto &tool) {
    return !IsSupportedSystemTool(tool);
  });

  AddGroup();

  /* a tap on the name only selects the row: some tools start without
     asking */
  for (const auto &tool : tools)
    AddValue(tool.descriptor.name.c_str(),
             [&tool]{ RunSystemTool(tool); },
             {.value = tool.origin == SystemTools::Origin::USER
              ? _("User") : _("System"),
              .description = tool.descriptor.description.c_str(),
              .description_size = TextSize::SMALL});

  GroupedListWidget::Prepare(parent, rc);
}

std::unique_ptr<Widget>
CreateSystemToolsPanel()
{
  return std::make_unique<SystemToolsPanel>();
}
