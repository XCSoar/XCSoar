// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "UserMapScale.hpp"
#include "Interface.hpp"
#include "UIState.hpp"
#include "Profile/Profile.hpp"
#include "Profile/Keys.hpp"
#include "Message.hpp"
#include "Language/Language.hpp"

#ifdef ENABLE_OPENGL
#include "ui/canvas/opengl/Globals.hpp"
#endif

#include <algorithm>

double
ClampUserMapScale(double scale) noexcept
{
  /* About 100 m across the short edge.  Cruise no longer raises this
     with minimum speed, so a manual zoom can go closer than that
     distance and a resize is not pulled back on the next step. */
  constexpr double scale_100m = 10;
  double scale_1600km = 1600 * 100;

#ifdef ENABLE_OPENGL
  if (OpenGL::max_map_scale > 0)
    scale_1600km = std::min(scale_1600km, double(OpenGL::max_map_scale));
#endif

  /* a small GPU max_map_scale can push the upper bound below the
     lower one; keep std::clamp() defined */
  const double closest = std::min(scale_100m, scale_1600km);
  return std::clamp(scale, closest, scale_1600km);
}

bool
DisableAutoZoomForManualScale() noexcept
{
  MapSettings &settings = CommonInterface::SetMapSettings();
  const DisplayMode mode = CommonInterface::GetUIState().display_mode;

  if (!settings.auto_zoom_enabled)
    return false;

  if (mode == DisplayMode::CIRCLING && settings.HasSeparateCirclingScale())
    return false;

  settings.auto_zoom_enabled = false;
  Profile::Set(ProfileKeys::AutoZoom, false);
  Message::AddMessage(_("Auto. zoom off"));
  return true;
}
