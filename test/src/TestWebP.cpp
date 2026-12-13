// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#ifdef ENABLE_COREGRAPHICS
#include "ui/canvas/apple/ImageDecoder.hpp"
#else
#include "ui/canvas/custom/LibWebP.hpp"
#endif

#include "ui/canvas/custom/UncompressedImage.hpp"
#include "TestUtil.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

/**
 * A lossless 2x2 image: opaque red, half transparent green, fully
 * transparent blue, opaque (10,20,30).
 */
static constexpr uint8_t image_2x2[] = {
  0x52, 0x49, 0x46, 0x46, 0x3a, 0x00, 0x00, 0x00, 0x57, 0x45, 0x42, 0x50,
  0x56, 0x50, 0x38, 0x4c, 0x2e, 0x00, 0x00, 0x00, 0x2f, 0x01, 0x40, 0x00,
  0x10, 0x1f, 0x20, 0x10, 0x48, 0x92, 0xd8, 0x1f, 0x75, 0x0d, 0x21, 0x01,
  0x41, 0xf5, 0xff, 0x2f, 0x81, 0x00, 0xc1, 0x88, 0xff, 0x4b, 0x02, 0x12,
  0xc2, 0x73, 0x59, 0x2e, 0x30, 0xf6, 0xa5, 0x4a, 0x28, 0x09, 0x10, 0x00,
  0x45, 0x19, 0x89, 0xe8, 0x7f, 0x30,
};

static bool
IsPixel(const uint8_t *p, unsigned r, unsigned g, unsigned b,
        unsigned a) noexcept
{
  return p[0] == r && p[1] == g && p[2] == b && p[3] == a;
}

static void
TestDecode()
{
  const auto image = LoadWebP(std::as_bytes(std::span{image_2x2}));
  ok1(image.IsDefined());
  if (!image.IsDefined()) {
    skip(7, 0, "decoder failed");
    return;
  }

  ok1(image.GetFormat() == UncompressedImage::Format::RGBA);
  ok1(image.GetWidth() == 2);
  ok1(image.GetHeight() == 2);

  const auto *const top = static_cast<const uint8_t *>(image.GetData());
  const auto *const bottom = top + image.GetPitch();

  ok1(IsPixel(top, 0xff, 0, 0, 0xff));

  /* straight alpha: the colour is not scaled by the alpha value */
  ok1(IsPixel(top + 4, 0, 0xff, 0, 0x80));

  /* the colour of a fully transparent pixel is not defined */
  ok1(bottom[3] == 0);
  ok1(IsPixel(bottom + 4, 10, 20, 30, 0xff));
}

static void
TestGarbage()
{
  /* a RIFF/WEBP header without an image */
  const auto header = std::as_bytes(std::span{image_2x2}).first(16);

  try {
    ok1(!LoadWebP(header).IsDefined());
  } catch (...) {
    ok1(true);
  }
}

int
main()
{
  plan_tests(8 + 1);

  TestDecode();
  TestGarbage();

  return exit_status();
}
