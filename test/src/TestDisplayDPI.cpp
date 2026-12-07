// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Hardware/DisplayDPI.hpp"
#include "TestUtil.hpp"

static void
CheckUnchanged(PixelSize size, UnsignedPoint2D dpi) noexcept
{
  const auto out = Display::AlignDpiToPixelAxes(size, dpi);
  ok1(out.x == dpi.x && out.y == dpi.y);
}

int
main()
{
  plan_tests(29);

  /* HiBreak: 824x1648 portrait pixels with landscape inches
     (xdpi=188, ydpi=667).  Pair the short physical edge with the
     short pixel edge. */
  {
    const auto out = Display::AlignDpiToPixelAxes({824, 1648}, {188, 667});
    ok1(out.x == 824u * 667u / 1648u);
    ok1(out.y == 1648u * 188u / 824u);
  }

  /* Same panel already rotated to landscape, axes still swapped. */
  {
    const auto out = Display::AlignDpiToPixelAxes({1648, 824}, {667, 188});
    ok1(out.x == 1648u * 188u / 824u);
    ok1(out.y == 824u * 667u / 1648u);
  }

  CheckUnchanged({824, 1648}, {334, 376});
  CheckUnchanged({1920, 1080}, {400, 400});
  CheckUnchanged({1080, 1920}, {400, 400});

  /* Square buffer: no pixel orientation to pair with. */
  CheckUnchanged({480, 480}, {96, 200});

  CheckUnchanged({0, 1648}, {188, 667});
  CheckUnchanged({824, 1648}, {0, 667});

  /* HiBreak Pro: millimetres are junk; Android density 300 is the
     6.13" 300 PPI panel. */
  {
    const auto out = Display::SanitizeDisplayDpi({824, 1648},
                                                 {188, 667}, 300);
    ok1(out.dpi.x == 300 && out.dpi.y == 300);
    ok1(out.font.x == 300 && out.font.y == 300);
  }

  /* Swapped axes but plausible; density matches after align. */
  {
    const auto out = Display::SanitizeDisplayDpi({800, 1280},
                                                 {200, 512}, 320);
    ok1(out.dpi.x == 320 && out.dpi.y == 320);
    ok1(out.font.x == 320 && out.font.y == 320);
  }

  /* Physical DPI within 20% of the density bucket: keep physical. */
  {
    const auto out = Display::SanitizeDisplayDpi({1080, 1920},
                                                 {440, 440}, 480);
    ok1(out.dpi.x == 440 && out.dpi.y == 440);
    ok1(out.font.x == 440 && out.font.y == 440);
  }

  /* Physical DPI far from density: use density. */
  {
    const auto out = Display::SanitizeDisplayDpi({1080, 1920},
                                                 {200, 200}, 400);
    ok1(out.dpi.x == 400 && out.dpi.y == 400);
    ok1(out.font.x == 400 && out.font.y == 400);
  }

  /* 373 dpi panel, density bucket 480.  Axes agree and the short
     edge is 2.9 inches, so buttons use the measurement.
     Type stays on the density, the v7.46 size. */
  {
    const auto out = Display::SanitizeDisplayDpi({1080, 2340},
                                                 {373, 373}, 480);
    ok1(out.dpi.x == 373 && out.dpi.y == 373);
    ok1(out.font.x == 480 && out.font.y == 480);
  }

  /* Same panel rotated to landscape.  Short edge is the height. */
  {
    const auto out = Display::SanitizeDisplayDpi({2340, 1080},
                                                 {373, 373}, 480);
    ok1(out.dpi.x == 373 && out.dpi.y == 373);
    ok1(out.font.x == 480 && out.font.y == 480);
  }

  /* Agreed and one step away, but the short edge is under 1.5
     inches, so the density bucket wins. */
  {
    const auto out = Display::SanitizeDisplayDpi({400, 800},
                                                 {373, 373}, 480);
    ok1(out.dpi.x == 480 && out.dpi.y == 480);
    ok1(out.font.x == 480 && out.font.y == 480);
  }

  /* Short edge over 12 inches: same fallback. */
  {
    const auto out = Display::SanitizeDisplayDpi({5000, 8000},
                                                 {373, 373}, 480);
    ok1(out.dpi.x == 480 && out.dpi.y == 480);
    ok1(out.font.x == 480 && out.font.y == 480);
  }

  /* No density: geometric align only. */
  {
    const auto out = Display::SanitizeDisplayDpi({824, 1648},
                                                 {188, 667}, 0);
    ok1(out.dpi.x == 824u * 667u / 1648u);
    ok1(out.dpi.y == 1648u * 188u / 824u);
    ok1(out.font.x == out.dpi.x && out.font.y == out.dpi.y);
  }

  return exit_status();
}
