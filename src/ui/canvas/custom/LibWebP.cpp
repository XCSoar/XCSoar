// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "LibWebP.hpp"
#include "UncompressedImage.hpp"

#include <webp/decode.h>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <utility>

UncompressedImage
LoadWebP(std::span<const std::byte> raw)
{
  const auto *data = reinterpret_cast<const uint8_t *>(raw.data());

  int width, height;
  if (!WebPGetInfo(data, raw.size(), &width, &height) ||
      width <= 0 || height <= 0)
    throw std::runtime_error("Not a WebP image");

  const std::size_t pitch = std::size_t(width) * 4;
  const std::size_t size = pitch * std::size_t(height);
  std::unique_ptr<uint8_t[]> pixels(new uint8_t[size]);

  if (WebPDecodeRGBAInto(data, raw.size(), pixels.get(), size,
                         int(pitch)) == nullptr)
    throw std::runtime_error("Failed to decode WebP image");

  return UncompressedImage(UncompressedImage::Format::RGBA, pitch,
                           unsigned(width), unsigned(height),
                           std::move(pixels));
}
