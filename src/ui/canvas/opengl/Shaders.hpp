// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/opengl/System.hpp"

class GLProgram;

namespace OpenGL {

/**
 * A shader that draws a solid color (#Attribute::COLOR).
 */
extern GLProgram *solid_shader;
extern GLint solid_projection, solid_modelview, solid_translate;

/**
 * A shader that copies the texture.
 */
extern GLProgram *texture_shader;
extern GLint texture_projection, texture_texture, solid_translate;

/**
 * A shader that copies the inverted texture.
 */
extern GLProgram *invert_shader;
extern GLint invert_projection, invert_texture, invert_translate;

/**
 * A shader that copies the texture's alpha channel, but replaces
 * the *constant* color (uniform alpha_fix_color_color).
 */
extern GLProgram *alpha_fix_color_shader;
extern GLint alpha_fix_color_projection, alpha_fix_color_texture,
  alpha_fix_color_translate, alpha_fix_color_color;

/**
 * A shader that multiplies the texture with #Attribute::COLOR.
 */
extern GLProgram *combine_texture_shader;
extern GLint combine_texture_projection, combine_texture_texture,
  combine_texture_translate;

/**
 * A shader that draws dashed lines (#Pen::Style).
 */
extern GLProgram *dashed_shader;
extern GLint dashed_projection, dashed_translate,
  dashed_resolution, dashed_start, dashed_period, dashed_ratio;

/**
 * A shader that draws a circle outline.
 */
extern GLProgram *circle_outline_shader;
extern GLint circle_outline_projection, circle_outline_translate,
  circle_outline_center, circle_outline_radius1, circle_outline_radius2,
  circle_outline_color;

/**
 * A shader that draws a filled circle.
 */
extern GLProgram *filled_circle_shader;
extern GLint filled_circle_projection, filled_circle_translate,
  filled_circle_center, filled_circle_radius1, filled_circle_radius2,
  filled_circle_color1, filled_circle_color2;

/**
 * A shader that draws a line with round ends and a smooth edge.  Each
 * segment is a quad around it; the #TEXCOORD attribute holds the
 * segment's two end points (x1, y1, x2, y2), and every fragment
 * within the #RADIUS attribute of the segment gets
 * #round_line_color.  The edge fades out over #round_line_softness
 * pixels.  A segment whose ends are the same point draws a dot.
 *
 * Fragments covered less than #round_line_min_coverage are
 * discarded; see #RoundLines for how this keeps overlapping
 * translucent segments from blending twice.
 */
extern GLProgram *round_line_shader;
extern GLint round_line_projection, round_line_translate,
  round_line_softness, round_line_min_coverage, round_line_color;

/**
 * DEM hillshade: height texture + colour ramp, sun as a uniform.
 * Null if the shader failed to compile (CPU GenerateSlopeImage).
 * Unshaded weather and a non-OpenGL build use the CPU bitmap.
 */
extern GLProgram *hillshade_shader;
extern GLint hillshade_projection, hillshade_translate,
  hillshade_height_tex, hillshade_ramp_tex,
  hillshade_texel_step, hillshade_sun, hillshade_contrast,
  hillshade_height_slope_factor, hillshade_height_div,
  hillshade_q, hillshade_do_shading, hillshade_contour_div,
  hillshade_contour_thickness, hillshade_height_texel,
  hillshade_height_origin, hillshade_height_span,
  hillshade_screen_origin, hillshade_screen_rot,
  hillshade_inv_draw_scale, hillshade_geo_center,
  hillshade_geo_bounds, hillshade_bake_uv;

/**
 * One-sample draw of a shade texture already baked by
 * #hillshade_shader.  Same projection as the baker, none of the
 * neighbour taps.
 */
extern GLProgram *hillshade_blit_shader;
extern GLint hillshade_blit_projection, hillshade_blit_translate,
  hillshade_blit_baked_tex,
  hillshade_blit_height_origin, hillshade_blit_height_span,
  hillshade_blit_screen_origin, hillshade_blit_screen_rot,
  hillshade_blit_inv_draw_scale, hillshade_blit_geo_center,
  hillshade_blit_geo_bounds;

/**
 * Throws on error.
 */
void InitShaders();

void DeinitShaders() noexcept;

void UpdateShaderProjectionMatrix() noexcept;

void
UpdateShaderTranslate() noexcept;

} // namespace OpenGL
