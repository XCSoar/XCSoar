// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/dim/Size.hpp"

#if defined(USE_FB) || defined(ANDROID)
#define HAVE_DPI_DETECTION
#endif

namespace UI { class Display; }

namespace Display {
  /**
   * Sets the displays x/y DPI
   * @param x Number of pixels per logical inch along the screen width
   * @param y Number of pixels per logical inch along the screen height
   */
  void SetForcedDPI(unsigned x_dpi, unsigned y_dpi);

/**
 * Pair each DPI axis with the matching pixel axis.
 *
 * Some Android panels report portrait pixels with landscape physical
 * size (or the reverse), so fonts scale from the long-edge DPI.
 * Unchanged when the pixel and inch orientations already agree, or
 * when the buffer is square.
 */
[[gnu::const]]
UnsignedPoint2D
AlignDpiToPixelAxes(PixelSize size, UnsignedPoint2D dpi) noexcept;

/**
 * Geometry DPI (pens, points, buttons) and the DPI type is
 * rasterised from.  They differ when a close panel measurement is
 * kept: buttons use the measurement, type stays on #density_dpi.
 */
struct SanitizedDpi {
  UnsignedPoint2D dpi;
  UnsignedPoint2D font;
};

/**
 * Align physical DPI to the pixel axes, then fall back to
 * #density_dpi when either axis is more than 20% away from it.
 * Axes that already agree, within one density step (320 to 480),
 * are kept for geometry when the short edge is 1.5 to 12 inches.
 * Type stays on the density bucket in that case.  density_dpi 0
 * skips the fallback.
 */
[[gnu::const]]
SanitizedDpi
SanitizeDisplayDpi(PixelSize size, UnsignedPoint2D physical,
                   unsigned density_dpi) noexcept;

#ifdef HAVE_DPI_DETECTION
/**
 * Record the screen DPI.  @p font_x_dpi and @p font_y_dpi are the
 * type DPI; 0 uses @p x_dpi and @p y_dpi.
 */
void
ProvideDPI(unsigned x_dpi, unsigned y_dpi,
           unsigned font_x_dpi, unsigned font_y_dpi) noexcept;

/**
 * This function gets called by our UI toolkit (the "Screen" library)
 * after it has determined the physical dimensions of the screen.
 */
void
ProvideSizeMM(unsigned width_pixels, unsigned height_pixels,
             unsigned width_mm, unsigned height_mm) noexcept;
#endif

/**
 * Pixel size paired with GetSizeMM() for DPI.  Wayland uses the
 * wl_output mode so compositor scale does not halve the density.
 */
[[gnu::const]]
PixelSize
GetSizeForDPI(const UI::Display &display) noexcept;

/**
 * Returns the number of pixels per logical inch along the screen
 * width and height.
 *
 * @param custom_dpi overide system dpi settings, but not command line dpi
 * @return Number of pixels per logical inch along the screen width/height
 */
[[gnu::const]]
UnsignedPoint2D
GetDPI(const UI::Display &display, unsigned custom_dpi=0) noexcept;

/**
 * DPI for type.  A forced or custom DPI wins.  Otherwise the font
 * DPI from ProvideDPI(), or GetDPI() when that was not set.
 */
[[gnu::pure]]
UnsignedPoint2D
GetFontDPI(const UI::Display &display, unsigned custom_dpi=0) noexcept;

}
