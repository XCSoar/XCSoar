// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ui/canvas/Bitmap.hpp"
#include "Screen/Debug.hpp"
#include "system/Path.hpp"
#include "io/FileMapping.hpp"

#ifdef ENABLE_COREGRAPHICS
#include "../apple/ImageDecoder.hpp"
#else
#include "LibPNG.hpp"
#include "LibJPEG.hpp"
#endif

#ifdef USE_LIBWEBP
#include "LibWebP.hpp"
#endif

#ifdef USE_LIBTIFF
#include "LibTiff.hpp"
#endif

#include "UncompressedImage.hpp"

#if defined(ENABLE_COREGRAPHICS) || defined(USE_LIBWEBP)
#define HAVE_WEBP
#endif

Bitmap::Bitmap(std::span<const std::byte> _buffer)
{
  Load(_buffer);
}

[[gnu::pure]]
static bool
IsJPEG(std::span<const std::byte> buffer) noexcept
{
  return buffer.size() >= 3 &&
    buffer[0] == std::byte{0xFF} &&
    buffer[1] == std::byte{0xD8} &&
    buffer[2] == std::byte{0xFF};
}

#ifdef HAVE_WEBP

/**
 * A WebP file is a RIFF container with the form type "WEBP".
 */
[[gnu::pure]]
static bool
IsWebP(std::span<const std::byte> buffer) noexcept
{
  return buffer.size() >= 12 &&
    buffer[0] == std::byte{'R'} &&
    buffer[1] == std::byte{'I'} &&
    buffer[2] == std::byte{'F'} &&
    buffer[3] == std::byte{'F'} &&
    buffer[8] == std::byte{'W'} &&
    buffer[9] == std::byte{'E'} &&
    buffer[10] == std::byte{'B'} &&
    buffer[11] == std::byte{'P'};
}

#endif

static UncompressedImage
DecompressImage(std::span<const std::byte> buffer)
{
#ifdef HAVE_WEBP
  if (IsWebP(buffer))
    return LoadWebP(buffer);
#endif

  return IsJPEG(buffer)
    ? LoadJPEG(buffer)
    : LoadPNG(buffer);
}

bool
Bitmap::Load(std::span<const std::byte> buffer, Type type)
{
  auto uncompressed = DecompressImage(buffer);
  return uncompressed.IsDefined() && Load(std::move(uncompressed), type);
}

static UncompressedImage
DecompressImageFile(Path path)
{
#ifdef USE_LIBTIFF
  if (path.EndsWithIgnoreCase(".tif") || path.EndsWithIgnoreCase(".tiff"))
    return LoadTiff(path);
#endif

  FileMapping map(path);
  return DecompressImage(map);
}

bool
Bitmap::LoadFile(Path path)
{
  auto uncompressed = DecompressImageFile(path);
  return uncompressed.IsDefined() && Load(std::move(uncompressed));
}
