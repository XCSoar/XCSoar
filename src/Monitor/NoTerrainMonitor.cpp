// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "NoTerrainMonitor.hpp"
#include "Interface.hpp"
#include "MainWindow.hpp"
#include "Message.hpp"
#include "Language/Language.hpp"
#include "Components.hpp"
#include "DataComponents.hpp"
#include "Engine/Airspace/Airspaces.hpp"

#include <algorithm>

void
NoTerrainMonitor::Check() noexcept
{
  if (done || terrain_loader != nullptr ||
      CommonInterface::main_window->HasDialog())
    return;

  done = true;

  if (data_components == nullptr || data_components->terrain != nullptr ||
      data_components->airspaces == nullptr)
    return;

  const auto airspaces = data_components->airspaces->QueryAll();
  if (std::none_of(airspaces.begin(), airspaces.end(),
                   [](const auto &airspace) {
                     return airspace.NeedGroundLevel();
                   }))
    return;

  Message::AddMessage(_("No terrain loaded. AGL airspace limits are "
                        "approximate."));
}
