// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Icon.hpp"
#include "Canvas.hpp"
#include "Screen/Layout.hpp"

#ifdef ENABLE_OPENGL
#include "opengl/Texture.hpp"
#include "opengl/Scope.hpp"

#include "opengl/Shaders.hpp"
#include "opengl/Program.hpp"
#else
#include "VirtualCanvas.hpp"
#endif

/**
 * Heuristic: if the caller's text colour is light, the background
 * is probably dark.  Threshold: average channel > 128.
 */
[[gnu::const]]
static bool
IsDarkBackground(Color text_color) noexcept
{
#ifdef GREYSCALE
  return text_color.GetLuminosity() > 128;
#else
  return (text_color.Red() + text_color.Green() +
          text_color.Blue()) > 384;
#endif
}

[[gnu::const]]
static unsigned
IconStretchFixed10(unsigned source_dpi) noexcept
{
  /* the icons were designed for PDAs at short eye distance; the 3/2
     factor reverses the 2/3 factor applied by Layout::Initialise()
     for small screens */
  return Layout::VptScale(72 * 1024 * 3 / 2) / source_dpi;
}

/**
 * The icons are rendered at this multiple of the resolution their
 * density bucket needs, so list views and the memory canvas have
 * enough texels when they scale.  Keep in sync with build/resource.mk.
 */
static constexpr unsigned ICON_SUPERSAMPLE = 3;

/* nominal densities of the icon variants (Android density buckets);
   ldpi is the 96 dpi desktop baseline rather than Android's 120 */
static constexpr unsigned ICON_LDPI = 96;
static constexpr unsigned ICON_MDPI = 160;
static constexpr unsigned ICON_XHDPI = 320;
static constexpr unsigned ICON_XXHDPI = 480;

/**
 * The physical display density: Layout::vdpi with the small-screen
 * viewing distance adjustment undone.
 */
[[gnu::pure]]
static unsigned
DisplayDensity() noexcept
{
  return Layout::small_screen ? Layout::vdpi * 3 / 2 : Layout::vdpi;
}

#ifndef ENABLE_OPENGL

[[gnu::pure]]
static PixelSize
MaskedIconSourceSize(const Bitmap &bitmap) noexcept
{
  /* left half is mask, right half is icon */
  return {bitmap.GetWidth() / 2, bitmap.GetHeight()};
}

static void
DrawMaskedIcon(Canvas &canvas, PixelPoint dest, PixelSize dest_size,
               const Bitmap &bitmap, bool invert) noexcept
{
  const PixelSize src_size = MaskedIconSourceSize(bitmap);
  const PixelPoint icon_src{(int)src_size.width, 0};

  if (invert) {
    if (dest_size == src_size)
      canvas.CopyNotOr(dest, dest_size, bitmap, icon_src);
    else {
      VirtualCanvas temp{dest_size};
      temp.Stretch({0, 0}, dest_size, bitmap, icon_src, src_size);
      canvas.CopyNotOr(dest, dest_size, temp, {0, 0});
    }
    return;
  }

  if (dest_size == src_size) {
    canvas.CopyOr(dest, dest_size, bitmap, {0, 0});
    canvas.CopyAnd(dest, dest_size, bitmap, icon_src);
    return;
  }

  VirtualCanvas temp{dest_size};
  temp.Stretch({0, 0}, dest_size, bitmap, {0, 0}, src_size);
  canvas.CopyOr(dest, dest_size, temp, {0, 0});
  temp.Stretch({0, 0}, dest_size, bitmap, icon_src, src_size);
  canvas.CopyAnd(dest, dest_size, temp, {0, 0});
}

#endif

void
MaskedIcon::LoadResource(ResourceId id, ResourceId mdpi_id,
                         ResourceId xhdpi_id, ResourceId xxhdpi_id,
                         bool center)
{
  /* pick the variant whose density bucket is nearest to the display;
     boundaries are midway between the buckets */
  const unsigned density = DisplayDensity();

  unsigned source_dpi = ICON_LDPI;
  if (density >= 400 && xxhdpi_id.IsDefined()) {
    id = xxhdpi_id;
    source_dpi = ICON_XXHDPI;
  } else if (density >= 240 && xhdpi_id.IsDefined()) {
    id = xhdpi_id;
    source_dpi = ICON_XHDPI;
  } else if (density >= 128 && mdpi_id.IsDefined()) {
    id = mdpi_id;
    source_dpi = ICON_MDPI;
  }

  const unsigned stretch =
    IconStretchFixed10(source_dpi * ICON_SUPERSAMPLE);
  bitmap.Load(id);

  assert(IsDefined());

  has_colors = bitmap.HasColors();

#ifdef ENABLE_OPENGL
  size = bitmap.GetSize();
#else
  size = MaskedIconSourceSize(bitmap);
#endif
  /* scale to the logical on-screen size; the bitmap keeps the
     supersampled texels and Draw() stretches them */
  size.width = size.width * stretch >> 10;
  size.height = size.height * stretch >> 10;

  if (center) {
    origin.x = size.width / 2;
    origin.y = size.height / 2;
  } else {
    origin.x = 0;
    origin.y = 0;
  }
}

void
MaskedIcon::Draw([[maybe_unused]] Canvas &canvas, PixelPoint p) const noexcept
{
  assert(IsDefined());

  p -= origin;

#ifdef ENABLE_OPENGL
  OpenGL::texture_shader->Use();

  const ScopeAlphaBlend alpha_blend;

  GLTexture &texture = *bitmap.GetNative();
  texture.Bind();
  texture.Draw(PixelRect(p, size), texture.GetRect());
#else
  DrawMaskedIcon(canvas, p, size, bitmap, false);
#endif
}

void
MaskedIcon::Draw(Canvas &canvas, PixelPoint p,
                 unsigned target_height) const noexcept
{
  assert(IsDefined());

  /* Zero asks for the native size. A zero bitmap still draws nothing. */
  if (target_height == 0)
    target_height = size.height;
  if (size.height == 0)
    return;

  /* The unscaled Draw() ignores the text colour. This overload must
     still invert a mono icon when the caller asked for a light one,
     including when the target height is already the native height. */
  const bool unscaled = target_height == size.height;
  const PixelSize scaled_size = unscaled
    ? size
    : PixelSize{
        size.width * target_height / size.height,
        target_height,
      };

  PixelPoint dest = p;
  if (unscaled)
    dest -= origin;
  else {
    dest.x -= int(origin.x * target_height / size.height);
    dest.y -= int(origin.y * target_height / size.height);
  }

#ifdef ENABLE_OPENGL
  const bool inverse = !has_colors &&
    IsDarkBackground(canvas.GetTextColor());

  if (inverse)
    OpenGL::invert_shader->Use();
  else
    OpenGL::texture_shader->Use();

  const ScopeAlphaBlend alpha_blend;

  GLTexture &texture = *bitmap.GetNative();
  texture.Bind();
  texture.Draw(PixelRect(dest, scaled_size), texture.GetRect());
#else
  const bool inverse = !has_colors &&
    IsDarkBackground(canvas.GetTextColor());

  DrawMaskedIcon(canvas, dest, scaled_size, bitmap, inverse);
#endif
}

void
MaskedIcon::Draw(Canvas &canvas, const PixelRect &rc,
                 [[maybe_unused]] bool inverse) const noexcept
{
  const PixelPoint position = rc.CenteredTopLeft(size);

#ifdef ENABLE_OPENGL
  /* detect dark backgrounds from the caller's text color rather than
     relying on the "inverse" parameter, which may not reflect the
     actual background (e.g. TabRenderer passes "selected" as
     inverse, but in dark mode *all* tabs have dark backgrounds).
     Skip inversion for colour icons (has_colors). */
  const bool dark_bg = !has_colors &&
    IsDarkBackground(canvas.GetTextColor());

  if (dark_bg)
    OpenGL::invert_shader->Use();
  else
    OpenGL::texture_shader->Use();

  const ScopeAlphaBlend alpha_blend;

  GLTexture &texture = *bitmap.GetNative();
  texture.Bind();
  texture.Draw(PixelRect(position, size), texture.GetRect());
#else
  const bool dark_bg = !has_colors &&
    IsDarkBackground(canvas.GetTextColor());

  DrawMaskedIcon(canvas, position, size, bitmap, dark_bg);
#endif
}
