// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DisplayDPI.hpp"
#include "ui/dim/Size.hpp"
#include "ui/display/Display.hpp"
#include "Math/Point2D.hpp"

#ifdef KOBO
#include "Kobo/Model.hpp"
#endif

#ifdef __APPLE__
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#else
#import <AppKit/AppKit.h>
#endif
#endif

#include <cassert>
#include <cstdint>

UnsignedPoint2D
Display::AlignDpiToPixelAxes(PixelSize size, UnsignedPoint2D dpi) noexcept
{
  if (size.width == 0 || size.height == 0 ||
      size.width == size.height ||
      dpi.x == 0 || dpi.y == 0)
    return dpi;

  const bool pixel_portrait = size.height > size.width;
  const bool inch_portrait =
    (uint64_t)size.height * dpi.x > (uint64_t)size.width * dpi.y;
  if (pixel_portrait == inch_portrait)
    return dpi;

  /* Physical width/height came from the unrotated panel.  Pair the
     shorter physical edge with the shorter pixel edge. */
  const unsigned x = (unsigned)((uint64_t)size.width * dpi.y / size.height);
  const unsigned y = (unsigned)((uint64_t)size.height * dpi.x / size.width);
  if (x == 0 || y == 0)
    return dpi;

  return {x, y};
}

static constexpr bool
DpiFarFrom(unsigned dpi, unsigned density) noexcept
{
  if (density == 0)
    return false;

  const unsigned slack = density / 5;
  return dpi > density + slack || density > dpi + slack;
}

/** Measured panels agree.  188 vs 667 does not. */
static constexpr bool
DpiAxesAgree(UnsignedPoint2D dpi) noexcept
{
  if (dpi.x == 0 || dpi.y == 0)
    return false;

  const unsigned lo = dpi.x < dpi.y ? dpi.x : dpi.y;
  const unsigned hi = dpi.x < dpi.y ? dpi.y : dpi.x;
  return (hi - lo) * 10 <= hi;
}

/** 320 to 480 is one bucket.  200 vs 400 is not. */
static constexpr bool
WithinOneDensityStep(unsigned dpi, unsigned density) noexcept
{
  if (dpi == 0 || density == 0)
    return false;

  const unsigned lo = dpi < density ? dpi : density;
  const unsigned hi = dpi < density ? density : dpi;
  return hi * 2 <= lo * 3;
}

/** shortcut: short edge outside 1.5–12 inches still uses density. */
static constexpr bool
ShortEdgeIsScreen(PixelSize size, UnsignedPoint2D dpi) noexcept
{
  if (size.width == 0 || size.height == 0 || dpi.x == 0 || dpi.y == 0)
    return false;

  const bool portrait = size.height > size.width;
  const unsigned px = portrait ? size.width : size.height;
  const unsigned dpi_short = portrait ? dpi.x : dpi.y;
  return px * 2 >= dpi_short * 3 && px <= dpi_short * 12;
}

static constexpr Display::SanitizedDpi
SameDpi(UnsignedPoint2D dpi) noexcept
{
  return {dpi, dpi};
}

Display::SanitizedDpi
Display::SanitizeDisplayDpi(PixelSize size, UnsignedPoint2D physical,
                            unsigned density_dpi) noexcept
{
  const auto dpi = AlignDpiToPixelAxes(size, physical);
  if (DpiFarFrom(dpi.x, density_dpi) || DpiFarFrom(dpi.y, density_dpi)) {
    /* Buttons follow the panel.  Type stays on the density bucket,
       which is what it used before this measurement was kept. */
    if (DpiAxesAgree(physical) &&
        WithinOneDensityStep(dpi.x, density_dpi) &&
        WithinOneDensityStep(dpi.y, density_dpi) &&
        ShortEdgeIsScreen(size, dpi))
      return {dpi, {density_dpi, density_dpi}};

    return SameDpi({density_dpi, density_dpi});
  }

  return SameDpi(dpi);
}

#ifndef ANDROID
static UnsignedPoint2D forced_dpi{};
#endif

#ifdef HAVE_DPI_DETECTION
static UnsignedPoint2D detected_dpi{};
/** 0 means type uses detected_dpi. */
static UnsignedPoint2D font_dpi{};
#endif

#if defined(USE_X11) || defined(USE_WAYLAND) || defined(MESA_KMS) || defined(HAVE_DPI_DETECTION)

static constexpr unsigned
MMToDPI(unsigned pixels, unsigned mm)
{
  /* 1 inch = 25.4 mm */
  return pixels * 254 / (mm * 10);
}

[[gnu::const]]
static UnsignedPoint2D
SizeMMToDPI(PixelSize size, PixelSize mm) noexcept
{
  if (size.width == 0 || size.height == 0 ||
      mm.width < 10 || mm.height < 10)
    return {96, 96};

  return {
    MMToDPI(size.width, mm.width),
    MMToDPI(size.height, mm.height),
  };
}

#endif

#if !defined(_WIN32) && !defined(USE_X11) && !defined(USE_WAYLAND) && !defined(MESA_KMS)
#ifndef __APPLE__
[[gnu::const]]
#endif
static unsigned
GetDPI()
{
#ifdef KOBO
  switch (DetectKoboModel()) {
  case KoboModel::GLO_HD:
  case KoboModel::CLARA_HD:
  case KoboModel::CLARA_2E:
  case KoboModel::LIBRA2:
  case KoboModel::LIBRA_H2O:
    return 300;

  case KoboModel::TOUCH2:
    return 167;

  default:
    /* Kobo Mini 200 dpi; Kobo Glo 212 dpi (according to Wikipedia) */
    return 200;
  }
#elif defined(__APPLE__)
#if TARGET_OS_IPHONE
  UIScreen *screen = [UIScreen mainScreen];
  float scale = [screen scale];
  return static_cast<unsigned>(scale * 160);
#else
  NSScreen *screen = [NSScreen mainScreen];
  float scale = [screen backingScaleFactor];
  return static_cast<unsigned>(scale * 115);
#endif
#else
  return 96;
#endif
}
#endif

void
Display::SetForcedDPI([[maybe_unused]] unsigned x_dpi, [[maybe_unused]] unsigned y_dpi)
{
#ifndef ANDROID
  forced_dpi = {x_dpi, y_dpi};
#endif
}

#ifdef HAVE_DPI_DETECTION

void
Display::ProvideDPI(unsigned x_dpi, unsigned y_dpi,
                    unsigned font_x_dpi, unsigned font_y_dpi) noexcept
{
  detected_dpi = {x_dpi, y_dpi};
  font_dpi = {font_x_dpi, font_y_dpi};
}

void
Display::ProvideSizeMM(unsigned width_pixels, unsigned height_pixels,
                       unsigned width_mm, unsigned height_mm) noexcept
{
  assert(width_pixels > 0);
  assert(height_pixels > 0);
  assert(width_mm > 0);
  assert(height_mm > 0);

  detected_dpi = AlignDpiToPixelAxes({width_pixels, height_pixels},
                                     SizeMMToDPI({width_pixels, height_pixels},
                                                 {width_mm, height_mm}));
  font_dpi = {};
}

#endif

PixelSize
Display::GetSizeForDPI([[maybe_unused]] const UI::Display &display) noexcept
{
#ifdef USE_WAYLAND
  const auto hardware = display.GetHardwareSize();
  if (hardware.width > 0 && hardware.height > 0)
    return hardware;
#endif
#if defined(USE_X11) || defined(USE_WAYLAND) || defined(MESA_KMS)
  return display.GetSize();
#else
  return {};
#endif
}

UnsignedPoint2D
Display::GetFontDPI([[maybe_unused]] const UI::Display &display,
                    unsigned custom_dpi) noexcept
{
#ifndef ANDROID
  if (forced_dpi.x > 0 && forced_dpi.y > 0)
    return forced_dpi;
#endif

  if (custom_dpi > 0)
    return {custom_dpi, custom_dpi};

#ifdef HAVE_DPI_DETECTION
  if (font_dpi.x > 0 && font_dpi.y > 0)
    return font_dpi;
#endif

  return GetDPI(display, custom_dpi);
}

UnsignedPoint2D
Display::GetDPI([[maybe_unused]] const UI::Display &display, unsigned custom_dpi) noexcept
{
#ifndef ANDROID
  if (forced_dpi.x > 0 && forced_dpi.y > 0)
    return forced_dpi;
#endif

  if (custom_dpi)
    return {custom_dpi, custom_dpi};

#ifdef HAVE_DPI_DETECTION
  if (detected_dpi.x > 0 && detected_dpi.y > 0)
    return detected_dpi;
#endif


#ifdef _WIN32
  return display.GetDPI();
#elif defined(USE_X11) || defined(USE_WAYLAND) || defined(MESA_KMS)
  return SizeMMToDPI(GetSizeForDPI(display), display.GetSizeMM());
#else
  const auto dpi = ::GetDPI();
  return {dpi, dpi};
#endif
}
