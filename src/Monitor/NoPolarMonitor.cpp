// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "NoPolarMonitor.hpp"
#include "Interface.hpp"
#include "Message.hpp"
#include "Dialogs/Message.hpp"
#include "Language/Language.hpp"

void
NoPolarMonitor::Check() noexcept
{
  if (done)
    return;

  if (!since_start.IsDefined()) {
    since_start.Update();
    return;
  }

  if (since_start.Elapsed() < std::chrono::seconds(30))
    return;

  /* before the message box, whose modal loop runs this timer again */
  done = true;

  const auto &settings = CommonInterface::GetComputerSettings();
  if (settings.polar.glide_polar_task.IsValid() ||
      settings.plane.polar_shape.reference_mass > 0)
    return;

  const char *message = _("No polar is set up, so final glide and speed "
                          "to fly are off. Set up a plane.");
  if (CommonInterface::Calculated().flight.flying)
    /* do not block the map in flight, e.g. after a restart */
    Message::AddMessage(message);
  else
    ShowMessageBox(message, _("Polar"), MB_OK | MB_ICONWARNING);
}
