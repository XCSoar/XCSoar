// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "BackgroundRenderer.hpp"
#include "Terrain/TerrainRenderer.hpp"
#include "Projection/WindowProjection.hpp"
#include "ui/canvas/Canvas.hpp"
#include "NMEA/Derived.hpp"

BackgroundRenderer::BackgroundRenderer() noexcept = default;
BackgroundRenderer::~BackgroundRenderer() noexcept = default;

bool
BackgroundRenderer::AreContoursVisible() const noexcept
{
  return renderer && renderer->AreContoursVisible();
}

unsigned
BackgroundRenderer::GetContourSpacing() const noexcept
{
  return renderer ? renderer->GetContourSpacing() : 0;
}

void
BackgroundRenderer::Flush() noexcept
{
  if (renderer != nullptr)
    renderer->Flush();
}

void
BackgroundRenderer::SetTerrain(const RasterTerrain *_terrain) noexcept
{
  terrain = _terrain;
  renderer.reset();
}

void
BackgroundRenderer::Draw(Canvas& canvas,
                         const WindowProjection& proj,
                         const TerrainRendererSettings &terrain_settings) noexcept
{
  const bool draw_terrain = terrain_settings.enable && terrain != nullptr;
  if (draw_terrain) {
    if (!renderer) {
      // defer creation until first draw because
      // the buffer size, smoothing etc is set by the
      // loaded terrain properties
      renderer.reset(new TerrainRenderer(*terrain));

#ifdef ENABLE_OPENGL
      if (full_resolution)
        renderer->SetQuantisationPixels(1);
#endif
    }

    renderer->SetSettings(terrain_settings);
#ifdef ENABLE_OPENGL
    renderer->SetScaleInFlux(scale_in_flux);
#endif
    if (renderer->Generate(proj, shading_angle)) {
#ifdef ENABLE_OPENGL
      /* Shade updates go to their own framebuffer.  Doing that
         after the screen clear makes a pan flash on Adreno. */
      renderer->PrepareShade();
#endif
      canvas.ClearWhite();
      renderer->Draw(canvas, proj);
      return;
    }
  }

  canvas.ClearWhite();
}

void
BackgroundRenderer::SetShadingAngle(const WindowProjection& projection,
                                    const TerrainRendererSettings &settings,
                                    const DerivedInfo &calculated) noexcept
{
  Angle angle;

  if (settings.slope_shading == SlopeShading::TOP_LEFT)
    angle = DEFAULT_SHADING_ANGLE + projection.GetScreenAngle();

  else if (settings.slope_shading == SlopeShading::WIND &&
      calculated.wind_available &&
      calculated.wind.norm >= 0.5)
    angle = calculated.wind.bearing;

  else if (settings.slope_shading == SlopeShading::SUN &&
           calculated.sun_data_available)
    angle = calculated.sun_azimuth;

  else
    angle = DEFAULT_SHADING_ANGLE;

  SetShadingAngle(projection, angle);
}

inline void
BackgroundRenderer::SetShadingAngle([[maybe_unused]] const WindowProjection& projection,
                                    Angle angle) noexcept
{
#ifdef ENABLE_OPENGL
  /* on OpenGL, the texture is rotated to apply the screen angle */
  shading_angle = angle;
#else
  shading_angle = angle - projection.GetScreenAngle();
#endif
}
