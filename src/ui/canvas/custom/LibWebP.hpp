// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstddef>
#include <span>

class UncompressedImage;

/**
 * Decode a WebP image to RGBA with straight (not premultiplied)
 * alpha.
 *
 * Throws on error.
 */
[[nodiscard]]
UncompressedImage
LoadWebP(std::span<const std::byte> raw);
