// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include <algorithm>
#include <cassert>
#include <memory>
#include <utility>

#include "ImageDecoder.hpp"
#include "system/Path.hpp"
#include "ui/canvas/custom/UncompressedImage.hpp"
#include "util/ScopeExit.hxx"

#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>

/**
 * CoreGraphics renders into premultiplied alpha.  Undo that, because
 * the other decoders return straight alpha.
 */
static void
UnpremultiplyAlpha(uint8_t *pixels, std::size_t n_pixels) noexcept
{
  for (const auto *const end = pixels + n_pixels * 4; pixels != end;
       pixels += 4) {
    const unsigned alpha = pixels[3];
    if (alpha == 0 || alpha == 0xff)
      continue;

    for (unsigned i = 0; i < 3; ++i)
      pixels[i] = uint8_t(std::min(
        (pixels[i] * 0xffu + alpha / 2) / alpha, 0xffu));
  }
}

/**
 * @param straight_alpha convert the premultiplied alpha that
 * CoreGraphics renders to straight alpha
 */
static UncompressedImage
CGImageToUncompressedImage(CGImageRef image,
                           bool straight_alpha=false) noexcept
{
  if (image == nullptr)
    return {};

  size_t width = CGImageGetWidth(image);
  size_t height = CGImageGetHeight(image);

  if ((0 == width) || (0 == height))
    return {};

  size_t bits_per_pixel = CGImageGetBitsPerPixel(image);
  size_t bits_per_component = CGImageGetBitsPerComponent(image);
  CGColorSpaceRef colorspace = CGImageGetColorSpace(image);

  size_t row_size;
  UncompressedImage::Format format;
  CGColorSpaceRef bitmap_colorspace;
  uint32_t bitmap_info;

  if ((8 == bits_per_pixel) &&
      (8 == bits_per_component) &&
      (CGColorSpaceGetModel(colorspace) == kCGColorSpaceModelMonochrome)) {
    row_size = width;
    format = UncompressedImage::Format::GRAY;
    static const CGColorSpaceRef grey_colorspace = CGColorSpaceCreateDeviceGray();
    bitmap_colorspace = grey_colorspace;
    bitmap_info = 0;
  } else {
    static const CGColorSpaceRef rgb_colorspace = CGColorSpaceCreateDeviceRGB();
    bitmap_colorspace = rgb_colorspace;
    if ((24 == bits_per_pixel) && (8 == bits_per_component)) {
      row_size = width * 3;
      format = UncompressedImage::Format::RGB;
      bitmap_info = kCGBitmapByteOrder32Big;
    } else {
      row_size = width * 4;
      format = UncompressedImage::Format::RGBA;
      bitmap_info = static_cast<uint32_t>(kCGImageAlphaPremultipliedLast) |
        static_cast<uint32_t>(kCGBitmapByteOrder32Big);
    }
  }

  std::unique_ptr<uint8_t[]> uncompressed(new uint8_t[height * row_size]());

  CGContextRef bitmap = CGBitmapContextCreate(uncompressed.get(), width, height,
                                              8, row_size, bitmap_colorspace,
                                              bitmap_info);
  if (nullptr == bitmap) {
    return {};
  }

  AtScopeExit(bitmap) { CFRelease(bitmap); };

  CGContextDrawImage(bitmap, CGRectMake(0, 0, width, height), image);

  if (straight_alpha && format == UncompressedImage::Format::RGBA)
    UnpremultiplyAlpha(uncompressed.get(), width * height);

  return UncompressedImage(format, row_size, width, height,
                           std::move(uncompressed));
}

UncompressedImage
LoadJPEGFile(Path path) noexcept
{
  CGDataProviderRef data_provider = CGDataProviderCreateWithFilename(path.c_str());
  if (nullptr == data_provider)
    return {};

  CGImageRef image =  CGImageCreateWithJPEGDataProvider(
      data_provider, nullptr, false, kCGRenderingIntentDefault);

  UncompressedImage result = CGImageToUncompressedImage(image);

  if (nullptr != image)
    CFRelease(image);
  CFRelease(data_provider);

  return result;
}

UncompressedImage
LoadJPEG(std::span<const std::byte> raw)
{
  assert(raw.data() != nullptr);

  CGDataProviderRef data_provider = CGDataProviderCreateWithData(
      nullptr, raw.data(), raw.size(), nullptr);
  if (nullptr == data_provider)
    return {};

  CGImageRef image = CGImageCreateWithJPEGDataProvider(
      data_provider, nullptr, false, kCGRenderingIntentDefault);

  UncompressedImage result = CGImageToUncompressedImage(image);

  if (nullptr != image)
    CFRelease(image);
  CFRelease(data_provider);

  return result;
}

UncompressedImage
LoadPNG(std::span<const std::byte> raw)
{
  assert(raw.data() != nullptr);

  CGDataProviderRef data_provider = CGDataProviderCreateWithData(
      nullptr, raw.data(), raw.size(), nullptr);
  if (nullptr == data_provider)
    return {};

  CGImageRef image = CGImageCreateWithPNGDataProvider(
      data_provider, nullptr, false, kCGRenderingIntentDefault);

  UncompressedImage result = CGImageToUncompressedImage(image);

  if (nullptr != image)
    CFRelease(image);
  CFRelease(data_provider);

  return result;
}

UncompressedImage
LoadPNG(Path path) noexcept
{
  CGDataProviderRef data_provider = CGDataProviderCreateWithFilename(path.c_str());
  if (nullptr == data_provider)
    return {};

  CGImageRef image =  CGImageCreateWithPNGDataProvider(
      data_provider, nullptr, false, kCGRenderingIntentDefault);

  UncompressedImage result = CGImageToUncompressedImage(image);

  if (nullptr != image)
    CFRelease(image);
  CFRelease(data_provider);

  return result;
}

UncompressedImage
LoadWebP(std::span<const std::byte> raw)
{
  assert(raw.data() != nullptr);

  CFDataRef data = CFDataCreateWithBytesNoCopy(
      nullptr, reinterpret_cast<const UInt8 *>(raw.data()), raw.size(),
      kCFAllocatorNull);
  if (nullptr == data)
    return {};

  AtScopeExit(data) { CFRelease(data); };

  CGImageSourceRef source = CGImageSourceCreateWithData(data, nullptr);
  if (nullptr == source)
    return {};

  AtScopeExit(source) { CFRelease(source); };

  CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, nullptr);

  UncompressedImage result = CGImageToUncompressedImage(image, true);

  if (nullptr != image)
    CFRelease(image);

  return result;
}
