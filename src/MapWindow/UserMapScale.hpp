// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/**
 * Clamp a continuous user map scale (keyboard, mouse wheel, pinch,
 * Lua) to the same min/max used by InputEvents::sub_SetZoom().
 *
 * The closest view is about 100 m across the short edge.  Manual zoom
 * is not held out at the cruise distance.
 */
[[nodiscard]] [[gnu::pure]]
double
ClampUserMapScale(double scale) noexcept;

/**
 * Turn auto-zoom off after a manual scale change.  No-op when
 * auto-zoom is already off, or while circling with circle-zoom.
 *
 * @return true if auto-zoom was disabled
 */
bool
DisableAutoZoomForManualScale() noexcept;
