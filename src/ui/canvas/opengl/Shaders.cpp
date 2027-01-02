// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Shaders.hpp"
#include "Program.hpp"
#include "Attribute.hpp"
#include "Globals.hpp"
#include "ui/dim/Point.hpp"
#include "LogFile.hpp"
#include "lib/fmt/RuntimeError.hxx"
#include "util/Exception.hxx"
#include "util/StringCompare.hxx"

#include <string>

#include <glm/gtc/type_ptr.hpp>

namespace OpenGL {

GLProgram *solid_shader;
GLint solid_projection, solid_modelview, solid_translate;

GLProgram *texture_shader;
GLint texture_projection, texture_texture, texture_translate;

GLProgram *invert_shader;
GLint invert_projection, invert_texture, invert_translate;

GLProgram *alpha_fix_color_shader = nullptr;
GLint alpha_fix_color_projection = 0, alpha_fix_color_texture = 0,
  alpha_fix_color_translate = 0, alpha_fix_color_color = 0;

GLProgram *combine_texture_shader;
GLint combine_texture_projection, combine_texture_texture,
  combine_texture_translate;

GLProgram *dashed_shader;
GLint dashed_projection, dashed_translate,
  dashed_start, dashed_direction, dashed_period, dashed_ratio;

GLProgram *circle_outline_shader;
GLint circle_outline_projection, circle_outline_translate,
  circle_outline_center, circle_outline_origin, circle_outline_radius,
  circle_outline_inner, circle_outline_color;

GLProgram *filled_circle_shader;
GLint filled_circle_projection, filled_circle_translate,
  filled_circle_center, filled_circle_origin, filled_circle_radius,
  filled_circle_inner, filled_circle_color1, filled_circle_color2;

GLProgram *round_line_shader;
GLint round_line_projection, round_line_translate,
  round_line_softness, round_line_min_coverage, round_line_color;

GLProgram *hillshade_shader;
GLint hillshade_projection, hillshade_translate,
  hillshade_height_tex, hillshade_ramp_tex,
  hillshade_texel_step, hillshade_sun, hillshade_contrast,
  hillshade_height_slope_factor, hillshade_height_div,
  hillshade_height_offset, hillshade_q,
  hillshade_do_shading, hillshade_contour_div,
  hillshade_contour_thickness, hillshade_height_texel,
  hillshade_height_origin, hillshade_height_span,
  hillshade_screen_origin, hillshade_screen_rot,
  hillshade_inv_draw_scale, hillshade_geo_center,
  hillshade_geo_bounds;

} // namespace OpenGL

#define GLSL_VERSION "#version 100\n"
#define GLSL_PRECISION "precision mediump float;\n"

static constexpr char solid_vertex_shader[] =
  GLSL_VERSION
  R"glsl(
    uniform mat4 projection;
    uniform mat4 modelview;
    uniform vec2 translate;
    attribute vec4 position;
    attribute vec4 color;
    varying vec4 colorvar;
    void main() {
      gl_Position = modelview * position;
      gl_Position.xy += translate;
      gl_Position = projection * gl_Position;
      colorvar = color;
    }
)glsl";

static constexpr char solid_fragment_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    varying vec4 colorvar;
    void main() {
      gl_FragColor = colorvar;
    }
)glsl";

static constexpr char texture_vertex_shader[] =
  GLSL_VERSION
  R"glsl(
    uniform mat4 projection;
    uniform vec2 translate;
    attribute vec4 position;
    attribute vec2 texcoord;
    varying vec2 texcoordvar;
    attribute vec4 color;
    varying vec4 colorvar;
    void main() {
      gl_Position = position;
      gl_Position.xy += translate;
      gl_Position = projection * gl_Position;
      texcoordvar = texcoord;
      colorvar = color;
    }
)glsl";

static constexpr char texture_fragment_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform sampler2D texture;
    varying vec2 texcoordvar;
    void main() {
      gl_FragColor = texture2D(texture, texcoordvar);
    }
)glsl";

static const char *const invert_vertex_shader = texture_vertex_shader;
static constexpr char invert_fragment_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform sampler2D texture;
    varying vec2 texcoordvar;
    void main() {
      vec4 texture_sample;
      vec4 color;
      vec4 alpha;
      texture_sample = texture2D(texture, texcoordvar);
      alpha = vec4(vec3(0),texture_sample.a);
      color = vec4(vec3(1) - texture_sample.rgb, 0);
      /* Workaround for the LIMA GPU driver for OpenVario:
       * Assigning the alpha component directly leads to
       * render errors in blending mode
       * Full-vector additions or multiplications however work.
       */
      gl_FragColor = color + alpha;
    }
)glsl";

static constexpr char alpha_fix_color_vertex_shader[] =
  GLSL_VERSION
  R"glsl(
    uniform mat4 projection;
    uniform vec2 translate;
    attribute vec4 position;
    attribute vec2 texcoord;
    varying vec2 texcoordvar;
    void main() {
      gl_Position = position;
      gl_Position.xy += translate;
      gl_Position = projection * gl_Position;
      texcoordvar = texcoord;
    }
)glsl";
static constexpr char alpha_fix_color_fragment_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform sampler2D texture;
    varying vec2 texcoordvar;
    uniform vec4 color;
    void main() {
      gl_FragColor = vec4(color.rgb, texture2D(texture, texcoordvar).a);
    }
)glsl";

static const char *const combine_texture_vertex_shader = texture_vertex_shader;
static constexpr char combine_texture_fragment_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform sampler2D texture;
    varying vec4 colorvar;
    varying vec2 texcoordvar;
    void main() {
      gl_FragColor = colorvar * texture2D(texture, texcoordvar);
    }
)glsl";

/* "dash" is the distance along the line in periods, computed per
   vertex (always highp): Mali-400 computes fragments in FP16, where
   squaring the pixel distance overflows beyond 256 px */
static constexpr char dashed_vertex_shader[] =
  GLSL_VERSION
  R"glsl(
    uniform mat4 projection;
    uniform vec2 translate;
    uniform highp vec2 start;
    uniform highp vec2 direction;
    uniform highp float period;
    attribute highp vec4 position;
    attribute vec4 color;
    varying vec4 colorvar;
    varying highp float dash;
    void main() {
      dash = dot(position.xy - start, direction) / period;
      gl_Position = position;
      gl_Position.xy += translate;
      gl_Position = projection * gl_Position;
      colorvar = color;
    }
)glsl";

static constexpr char dashed_fragment_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform float ratio;
    varying highp float dash;
    varying vec4 colorvar;
    void main() {
      if (fract(dash) > ratio)
        discard;

      gl_FragColor = colorvar;
    }
)glsl";

/* "f" is the squared distance from the centre in units of the
   radius, minus 1: negative inside, 0 on the edge.  It is the sum of
   "linear", which is linear in the position and therefore exact when
   interpolated, and the square of "local", the position relative to
   an origin in the visible area.  The vertex shader computes them in
   FP32; near the edge both stay small, so FP16 fragments (Mali-400)
   resolve "f" even for huge circles.
   "highp" because some (Adreno) GPUs have severe rounding errors
   with "mediump". */
static constexpr char circle_vertex_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform mat4 projection;
    uniform vec2 translate;
    uniform highp vec2 center;
    uniform highp vec2 origin;
    uniform highp float radius;
    attribute highp vec4 position;
    varying highp vec2 local;
    varying highp float linear;
    void main() {
      highp vec2 d = (origin - center) / radius;
      local = (position.xy - origin) / radius;
      linear = dot(d, d) - 1.0 + 2.0 * dot(d, local);
      gl_Position = position;
      gl_Position.xy += translate;
      gl_Position = projection * gl_Position;
    }
)glsl";

/* "inner" is "f" on the inner edge of the pen */
static constexpr char circle_outline_fragment_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform highp float inner;
    uniform vec4 color;
    varying highp vec2 local;
    varying highp float linear;
    void main() {
      highp float f = linear + dot(local, local);
      if (f < inner || f > 0.0) discard;
      gl_FragColor = color;
    }
)glsl";

static constexpr char filled_circle_fragment_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform highp float inner;
    uniform vec4 color1;
    uniform vec4 color2;
    varying highp vec2 local;
    varying highp float linear;
    void main() {
      highp float f = linear + dot(local, local);
      if (f > 0.0) discard;

      if (f < inner)
        gl_FragColor = color1;
      else
        gl_FragColor = color2;
    }
)glsl";

static constexpr char round_line_vertex_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform mat4 projection;
    uniform vec2 translate;
    attribute vec4 position;
    attribute vec4 texcoord;
    attribute float radius;
    varying highp vec2 vert_pos;
    varying highp vec4 segment;
    varying highp float radiusvar;
    void main() {
      vert_pos = position.xy;
      segment = texcoord;
      radiusvar = radius;
      gl_Position = position;
      gl_Position.xy += translate;
      gl_Position = projection * gl_Position;
    }
)glsl";

static constexpr char round_line_fragment_shader[] =
  GLSL_VERSION
  GLSL_PRECISION
  R"glsl(
    uniform float softness;
    uniform float min_coverage;
    uniform vec4 color;
    varying highp vec2 vert_pos;
    varying highp vec4 segment;
    varying highp float radiusvar;
    void main() {
      highp vec2 a = segment.xy;
      highp vec2 ab = segment.zw - a;
      highp float length2 = dot(ab, ab);
      highp float t = length2 > 0.0
        ? clamp(dot(vert_pos - a, ab) / length2, 0.0, 1.0)
        : 0.0;
      highp float d = distance(vert_pos, a + t * ab);

      /* how much of the pixel is inside, faded over the soft edge;
         the S curve makes a wide soft edge look like a gradient
         instead of a flat band */
      float coverage = smoothstep(0.0, 1.0,
                                  (radiusvar - d) / softness + 0.5);
      if (coverage <= 0.0 || coverage < min_coverage) discard;

      gl_FragColor = vec4(color.rgb, color.a * coverage);
    }
)glsl";

static constexpr char hillshade_vertex_shader[] =
  R"glsl(
    uniform mat4 projection;
    uniform vec2 translate;
    attribute vec4 position;
    attribute vec2 texcoord;
    varying vec2 texcoordvar;
    /* Map pixels, before the canvas translate.  The fragment
       shader turns this back into longitude and latitude. */
    #if defined(FRAGMENT_HIGHP)
    varying highp vec2 screenpos;
    #else
    varying vec2 screenpos;
    #endif
    void main() {
      screenpos = position.xy;
      gl_Position = position;
      gl_Position.xy += translate;
      gl_Position = projection * gl_Position;
      texcoordvar = texcoord;
    }
)glsl";

static constexpr char hillshade_fragment_shader[] =
  R"glsl(
    /* Always mediump: Mali-400 has no fragment highp, and forming
       int16 as 0..65535 is not representable (mediump is ±16384). */
    precision mediump float;
    /* Texture coordinates need highp. FP16 has 1/2048 resolution 
       at value 1.0, half a texel of a 1024 wide texture. This
       leads to rounding errors every few columns/rows */
    #if defined(FRAGMENT_HIGHP)
    #define UV highp
    #else
    #define UV mediump
    #endif
    uniform sampler2D height_tex;
    uniform sampler2D ramp_tex;
    uniform UV vec2 texel_step;
    uniform vec3 sun;
    uniform float contrast;
    uniform float height_slope_factor;
    uniform float height_div;
    uniform float height_offset;
    uniform float q;
    uniform float do_shading;
    uniform float contour_div;
    uniform float contour_thickness;
    uniform UV vec2 height_texel;
    /* Logical (0, 0) in the height texture, and the stored size.
       Zero origin leaves every coordinate unchanged. */
    #if defined(FRAGMENT_HIGHP)
    uniform highp vec2 height_origin;
    uniform highp vec2 height_span;
    #else
    uniform vec2 height_origin;
    uniform vec2 height_span;
    #endif
    varying vec2 texcoordvar;
    #if defined(FRAGMENT_HIGHP)
    varying highp vec2 screenpos;
    #else
    varying vec2 screenpos;
    #endif
    #if defined(FRAGMENT_HIGHP)
    uniform highp vec2 screen_origin;
    uniform highp vec2 screen_rot;
    uniform highp float inv_draw_scale;
    uniform highp vec2 geo_center;
    /* mid longitude, 1/width, north, 1/height. */
    uniform highp vec4 geo_bounds;
    #endif

    /* One step past the stored edge is the sample that stayed put. */
    UV vec2 ring_offset(UV vec2 p) {
      if (height_origin.x != 0.0) {
        if (p.x >= height_span.x) p.x -= height_span.x;
        else if (p.x < 0.0) p.x += height_span.x;
      }
      if (height_origin.y != 0.0) {
        if (p.y >= height_span.y) p.y -= height_span.y;
        else if (p.y < 0.0) p.y += height_span.y;
      }
      return p;
    }

    /* Screen position to the height texel.  A triangle pair
       interpolates the corners along the diagonal, which slides
       terrain off airspace once the view is many degrees wide.
       shortcut: uses cos(), not the fastcosine table, about one
       pixel at the edge of a continental view, upgrade if that
       residual shows.  Without fragment highp, keep the texcoord. */
    UV vec2 terrain_uv() {
#if defined(FRAGMENT_HIGHP)
      highp vec2 d = screenpos - screen_origin;
      highp float rx = d.x * screen_rot.x - d.y * screen_rot.y;
      highp float ry = d.y * screen_rot.x + d.x * screen_rot.y;
      highp float lat = geo_center.x - ry * inv_draw_scale;
      highp float lat_c = clamp(lat, -1.3962634, 1.3962634);
      highp float lon = geo_center.y +
        rx * inv_draw_scale / max(cos(lat_c), 0.02);
      highp float dl = lon - geo_bounds.x;
      if (dl > 3.14159265)
        dl -= 6.2831853;
      else if (dl < -3.14159265)
        dl += 6.2831853;
      highp float fx = clamp(dl * geo_bounds.y + 0.5, 0.0, 1.0);
      highp float fy = clamp((geo_bounds.z - lat) * geo_bounds.w,
                             0.0, 1.0);
      return ring_offset(vec2(height_origin.x + fx * height_span.x,
                              height_origin.y + fy * height_span.y));
#else
      return texcoordvar;
#endif
    }

    /* R is the low byte, G the high byte of the little-endian
       height.  GLES 3 has no luminance-alpha texture. */
    vec2 unpack_height(vec4 t) {
      return vec2(floor(t.r * 255.0 + 0.5),
                  floor(t.g * 255.0 + 0.5));
    }

    /* TerrainHeight::IsSpecial(): value <= -30000.
       -32768 → hi=128; -30000 → hi=138 lo=208.  Do not reconstruct
       those heights (they do not fit in mediump). */
    bool is_special(vec2 b) {
      return b.y >= 128.0 &&
             (b.y < 138.0 || (b.y == 138.0 && b.x <= 208.0));
    }

    float height(vec2 b) {
      float h = (b.y >= 128.0)
        ? ((b.y - 256.0) * 256.0 + b.x)
        : (b.y * 256.0 + b.x);
      return clamp(h, -16383.0, 16383.0);
    }

    vec4 ramp_lookup(float h_idx, float sindex) {
      return texture2D(ramp_tex, vec2((h_idx + 0.5) / 256.0,
                                      (sindex + 64.5) / 128.0));
    }

    float contour_interval(float h) {
      if (h <= 0.0)
        return 0.0;
      return min(254.0, floor(h / contour_div));
    }

    /* True when this height texel starts a new contour interval,
       matching the CPU neighbour test. */
    bool contour_edge(UV vec2 uv) {
      uv = ring_offset(uv);
      vec2 b = unpack_height(texture2D(height_tex, uv));
      float h = is_special(b) ? 0.0 : height(b);
      vec2 b_up = unpack_height(texture2D(height_tex,
          ring_offset(uv - vec2(0.0, height_texel.y))));
      vec2 b_lf = unpack_height(texture2D(height_tex,
          ring_offset(uv - vec2(height_texel.x, 0.0))));
      float h_up = is_special(b_up) ? 0.0 : height(b_up);
      float h_lf = is_special(b_lf) ? 0.0 : height(b_lf);
      float ci = contour_interval(h);
      return ci != contour_interval(h_up) ||
             ci != contour_interval(h_lf);
    }

    void main() {
      UV vec2 uv = terrain_uv();
      vec2 b = unpack_height(texture2D(height_tex, uv));
      if (is_special(b)) {
        gl_FragColor = ramp_lookup(255.0, 0.0);
        return;
      }

      float h = height(b);
      float h_idx = min(254.0,
                        max(0.0, floor((h - height_offset) / height_div)));
      float sindex = 0.0;

      if (do_shading > 0.5) {
        vec2 b_above = unpack_height(texture2D(height_tex,
            ring_offset(uv - vec2(0.0, texel_step.y))));
        vec2 b_below = unpack_height(texture2D(height_tex,
            ring_offset(uv + vec2(0.0, texel_step.y))));
        vec2 b_left = unpack_height(texture2D(height_tex,
            ring_offset(uv - vec2(texel_step.x, 0.0))));
        vec2 b_right = unpack_height(texture2D(height_tex,
            ring_offset(uv + vec2(texel_step.x, 0.0))));

        if (!is_special(b_above) && !is_special(b_below) &&
            !is_special(b_left) && !is_special(b_right)) {
          /* Interior neighbour step. The CPU shrinks this at the
             border. Dividing here keeps mediump in range.
             sval/sindex truncate toward zero, matching the CPU. */
          float p32 = clamp(height(b_above) - height(b_below),
                            -512.0, 512.0);
          float p22 = clamp(height(b_right) - height(b_left),
                            -512.0, 512.0);
          float span = max(2.0 * q, 1.0);
          float n0 = p22 / span;
          float n1 = p32 / span;
          float n2 = height_slope_factor;
          /* FP16 squares overflow past 255. The lighting ratio
             is unchanged when all three are scaled together. */
          float peak = max(abs(n0), max(abs(n1), abs(n2)));
          if (peak > 128.0) {
            float inv = 128.0 / peak;
            n0 *= inv;
            n1 *= inv;
            n2 *= inv;
          }
          float mag = sqrt(n0 * n0 + n1 * n1 + n2 * n2);
          float num = n2 * sun.z + n0 * sun.x + n1 * sun.y;
          float sval = mag > 0.0 ? float(int(num / mag)) : 0.0;
          sindex = float(int((sval - sun.z) * contrast / 128.0));
          sindex = clamp(sindex, -63.0, 63.0);
        }
      }

      if (contour_div > 0.5) {
        /* ApplyContourExpansion() paints several matrix pixels.
           The matrix is finer than the screen, so one texel is
           thinner than a pixel and the line disappears. */
        bool on_contour = contour_edge(uv);
        if (!on_contour && contour_thickness > 1.5) {
          float tl = floor(contour_thickness * 0.5);
          float br = floor((contour_thickness - 1.0) * 0.5);
          for (int j = -3; j <= 3; ++j) {
            for (int i = -3; i <= 3; ++i) {
              float fx = float(i);
              float fy = float(j);
              if (i == 0 && j == 0)
                continue;
              if (fx < -br || fx > tl || fy < -br || fy > tl)
                continue;
              if (contour_edge(uv +
                               vec2(fx * height_texel.x,
                                    fy * height_texel.y)))
                on_contour = true;
            }
          }
        }
        if (on_contour)
          sindex = -64.0;
      }

      gl_FragColor = ramp_lookup(h_idx, sindex);
    }
)glsl";

static void
CompileAttachShader(GLProgram &program, GLenum type, const char *code)
{
  GLShader shader(type);
  shader.Source(code);
  shader.Compile();

  if (shader.GetCompileStatus() != GL_TRUE) {
    char log[1000];
    shader.GetInfoLog(log, sizeof(log));
    throw FmtRuntimeError("Shader compiler failed: {}", log);
  }

  program.AttachShader(shader);
}

static GLProgram *
CompileProgram(const char *vertex_shader, const char *fragment_shader)
{
  GLProgram *program = new GLProgram();
  CompileAttachShader(*program, GL_VERTEX_SHADER, vertex_shader);
  CompileAttachShader(*program, GL_FRAGMENT_SHADER, fragment_shader);
  return program;
}

static void
LinkProgram(GLProgram &program)
{
  program.Link();

  if (program.GetLinkStatus() != GL_TRUE) {
    char log[1000];
    program.GetInfoLog(log, sizeof(log));
    throw FmtRuntimeError("Shader linker failed: {}", log);
  }
}

/**
 * Does the GPU really compute "highp" fragment floats?  Mesa's Lima
 * driver (Mali-400/450) accepts "highp" and reports 23 bits, but
 * computes fragments in FP16 (docs/drivers/lima.rst), so
 * GL_FRAGMENT_PRECISION_HIGH cannot be trusted there.
 */
static bool
HasFragmentHighp() noexcept
{
  const char *renderer = (const char *)glGetString(GL_RENDERER);
  return renderer == nullptr ||
    (!StringStartsWith(renderer, "Mali400") &&
     !StringStartsWith(renderer, "Mali450"));
}

void
OpenGL::InitShaders()
{
  DeinitShaders();

  solid_shader = CompileProgram(solid_vertex_shader, solid_fragment_shader);
  solid_shader->BindAttribLocation(Attribute::POSITION, "position");
  solid_shader->BindAttribLocation(Attribute::COLOR, "color");
  LinkProgram(*solid_shader);

  solid_projection = solid_shader->GetUniformLocation("projection");
  solid_modelview = solid_shader->GetUniformLocation("modelview");
  solid_translate = solid_shader->GetUniformLocation("translate");

  solid_shader->Use();
  glUniformMatrix4fv(solid_modelview, 1, GL_FALSE,
                     glm::value_ptr(glm::mat4(1)));

  texture_shader = CompileProgram(texture_vertex_shader, texture_fragment_shader);
  texture_shader->BindAttribLocation(Attribute::POSITION, "position");
  texture_shader->BindAttribLocation(Attribute::TEXCOORD, "texcoord");
  LinkProgram(*texture_shader);

  texture_projection = texture_shader->GetUniformLocation("projection");
  texture_texture = texture_shader->GetUniformLocation("texture");
  texture_translate = texture_shader->GetUniformLocation("translate");

  texture_shader->Use();
  glUniform1i(texture_texture, 0);

  invert_shader = CompileProgram(invert_vertex_shader, invert_fragment_shader);
  invert_shader->BindAttribLocation(Attribute::POSITION, "position");
  invert_shader->BindAttribLocation(Attribute::TEXCOORD, "texcoord");
  LinkProgram(*invert_shader);

  invert_projection = invert_shader->GetUniformLocation("projection");
  invert_texture = invert_shader->GetUniformLocation("texture");
  invert_translate = invert_shader->GetUniformLocation("translate");

  invert_shader->Use();
  glUniform1i(invert_texture, 0);

  alpha_fix_color_shader = CompileProgram(alpha_fix_color_vertex_shader,
    alpha_fix_color_fragment_shader);
  alpha_fix_color_shader->BindAttribLocation(Attribute::POSITION, "position");
  alpha_fix_color_shader->BindAttribLocation(Attribute::TEXCOORD, "texcoord");
  LinkProgram(*alpha_fix_color_shader);

  alpha_fix_color_projection = alpha_fix_color_shader->GetUniformLocation("projection");
  alpha_fix_color_texture = alpha_fix_color_shader->GetUniformLocation("texture");
  alpha_fix_color_translate = alpha_fix_color_shader->GetUniformLocation("translate");
  alpha_fix_color_color = alpha_fix_color_shader->GetUniformLocation("color");

  alpha_fix_color_shader->Use();
  glUniform1i(alpha_fix_color_texture, 0);

  combine_texture_shader = CompileProgram(combine_texture_vertex_shader,
                                          combine_texture_fragment_shader);
  combine_texture_shader->BindAttribLocation(Attribute::POSITION, "position");
  combine_texture_shader->BindAttribLocation(Attribute::TEXCOORD, "texcoord");
  combine_texture_shader->BindAttribLocation(Attribute::COLOR, "color");
  LinkProgram(*combine_texture_shader);

  combine_texture_projection =
    combine_texture_shader->GetUniformLocation("projection");
  combine_texture_texture =
    combine_texture_shader->GetUniformLocation("texture");
  combine_texture_translate =
    combine_texture_shader->GetUniformLocation("translate");

  combine_texture_shader->Use();
  glUniform1i(combine_texture_texture, 0);

  dashed_shader = CompileProgram(dashed_vertex_shader, dashed_fragment_shader);
  dashed_shader->BindAttribLocation(Attribute::POSITION, "position");
  dashed_shader->BindAttribLocation(Attribute::COLOR, "color");
  LinkProgram(*dashed_shader);

  dashed_projection = dashed_shader->GetUniformLocation("projection");
  dashed_translate = dashed_shader->GetUniformLocation("translate");
  dashed_start = dashed_shader->GetUniformLocation("start");
  dashed_direction = dashed_shader->GetUniformLocation("direction");
  dashed_period = dashed_shader->GetUniformLocation("period");
  dashed_ratio = dashed_shader->GetUniformLocation("ratio");

  circle_outline_shader = CompileProgram(circle_vertex_shader, circle_outline_fragment_shader);
  circle_outline_shader->BindAttribLocation(Attribute::POSITION, "position");
  LinkProgram(*circle_outline_shader);

  circle_outline_projection = circle_outline_shader->GetUniformLocation("projection");
  circle_outline_translate = circle_outline_shader->GetUniformLocation("translate");
  circle_outline_center = circle_outline_shader->GetUniformLocation("center");
  circle_outline_origin = circle_outline_shader->GetUniformLocation("origin");
  circle_outline_radius = circle_outline_shader->GetUniformLocation("radius");
  circle_outline_inner = circle_outline_shader->GetUniformLocation("inner");
  circle_outline_color = circle_outline_shader->GetUniformLocation("color");

  filled_circle_shader = CompileProgram(circle_vertex_shader, filled_circle_fragment_shader);
  filled_circle_shader->BindAttribLocation(Attribute::POSITION, "position");
  LinkProgram(*filled_circle_shader);

  filled_circle_projection = filled_circle_shader->GetUniformLocation("projection");
  filled_circle_translate = filled_circle_shader->GetUniformLocation("translate");
  filled_circle_center = filled_circle_shader->GetUniformLocation("center");
  filled_circle_origin = filled_circle_shader->GetUniformLocation("origin");
  filled_circle_radius = filled_circle_shader->GetUniformLocation("radius");
  filled_circle_inner = filled_circle_shader->GetUniformLocation("inner");
  filled_circle_color1 = filled_circle_shader->GetUniformLocation("color1");
  filled_circle_color2 = filled_circle_shader->GetUniformLocation("color2");

  round_line_shader = CompileProgram(round_line_vertex_shader,
                                     round_line_fragment_shader);
  round_line_shader->BindAttribLocation(Attribute::POSITION, "position");
  round_line_shader->BindAttribLocation(Attribute::TEXCOORD, "texcoord");
  round_line_shader->BindAttribLocation(Attribute::RADIUS, "radius");
  LinkProgram(*round_line_shader);

  round_line_projection = round_line_shader->GetUniformLocation("projection");
  round_line_translate = round_line_shader->GetUniformLocation("translate");
  round_line_softness = round_line_shader->GetUniformLocation("softness");
  round_line_min_coverage =
    round_line_shader->GetUniformLocation("min_coverage");
  round_line_color = round_line_shader->GetUniformLocation("color");

  try {
    /* the hillshade shaders use FRAGMENT_HIGHP instead of
       GL_FRAGMENT_PRECISION_HIGH; its definition follows the
       #version line */
    const std::string define = HasFragmentHighp()
      ? "#ifdef GL_FRAGMENT_PRECISION_HIGH\n#define FRAGMENT_HIGHP\n#endif\n"
      : "";
    if (define.empty())
      LogFmt("OpenGL: no real fragment highp; "
             "hillshade uses texture coordinates");

    const std::string vertex = GLSL_VERSION + define + hillshade_vertex_shader;
    const std::string fragment =
      GLSL_VERSION + define + hillshade_fragment_shader;
    hillshade_shader = CompileProgram(vertex.c_str(), fragment.c_str());
    hillshade_shader->BindAttribLocation(Attribute::POSITION, "position");
    hillshade_shader->BindAttribLocation(Attribute::TEXCOORD, "texcoord");
    LinkProgram(*hillshade_shader);

    hillshade_projection = hillshade_shader->GetUniformLocation("projection");
    hillshade_translate = hillshade_shader->GetUniformLocation("translate");
    hillshade_height_tex = hillshade_shader->GetUniformLocation("height_tex");
    hillshade_ramp_tex = hillshade_shader->GetUniformLocation("ramp_tex");
    hillshade_texel_step = hillshade_shader->GetUniformLocation("texel_step");
    hillshade_sun = hillshade_shader->GetUniformLocation("sun");
    hillshade_contrast = hillshade_shader->GetUniformLocation("contrast");
    hillshade_height_slope_factor =
      hillshade_shader->GetUniformLocation("height_slope_factor");
    hillshade_height_div = hillshade_shader->GetUniformLocation("height_div");
    hillshade_height_offset =
      hillshade_shader->GetUniformLocation("height_offset");
    hillshade_q = hillshade_shader->GetUniformLocation("q");
    hillshade_do_shading = hillshade_shader->GetUniformLocation("do_shading");
    hillshade_contour_div = hillshade_shader->GetUniformLocation("contour_div");
    hillshade_contour_thickness =
      hillshade_shader->GetUniformLocation("contour_thickness");
    hillshade_height_texel = hillshade_shader->GetUniformLocation("height_texel");
    hillshade_height_origin =
      hillshade_shader->GetUniformLocation("height_origin");
    hillshade_height_span =
      hillshade_shader->GetUniformLocation("height_span");
    hillshade_screen_origin =
      hillshade_shader->GetUniformLocation("screen_origin");
    hillshade_screen_rot =
      hillshade_shader->GetUniformLocation("screen_rot");
    hillshade_inv_draw_scale =
      hillshade_shader->GetUniformLocation("inv_draw_scale");
    hillshade_geo_center =
      hillshade_shader->GetUniformLocation("geo_center");
    hillshade_geo_bounds =
      hillshade_shader->GetUniformLocation("geo_bounds");

    hillshade_shader->Use();
    glUniform1i(hillshade_height_tex, 0);
    glUniform1i(hillshade_ramp_tex, 1);
    glUniform2f(hillshade_height_origin, 0.f, 0.f);
    glUniform2f(hillshade_height_span, 1.f, 1.f);
  } catch (...) {
    delete hillshade_shader;
    hillshade_shader = nullptr;
    LogFmt("OpenGL: hillshade shader failed ({}); using CPU",
           GetFullMessage(std::current_exception()));
  }
}

void
OpenGL::DeinitShaders() noexcept
{
  delete round_line_shader;
  round_line_shader = nullptr;
  delete hillshade_shader;
  hillshade_shader = nullptr;
  delete filled_circle_shader;
  filled_circle_shader = nullptr;
  delete circle_outline_shader;
  circle_outline_shader = nullptr;
  delete dashed_shader;
  dashed_shader = nullptr;
  delete combine_texture_shader;
  combine_texture_shader = nullptr;
  delete alpha_fix_color_shader;
  alpha_fix_color_shader = nullptr;
  delete invert_shader;
  invert_shader = nullptr;
  delete texture_shader;
  texture_shader = nullptr;
  delete solid_shader;
  solid_shader = nullptr;
}

void
OpenGL::UpdateShaderProjectionMatrix() noexcept
{
  alpha_fix_color_shader->Use();
  glUniformMatrix4fv(alpha_fix_color_projection, 1, GL_FALSE,
                     glm::value_ptr(projection_matrix));

  invert_shader->Use();
  glUniformMatrix4fv(invert_projection, 1, GL_FALSE,
                     glm::value_ptr(projection_matrix));

  texture_shader->Use();
  glUniformMatrix4fv(texture_projection, 1, GL_FALSE,
                     glm::value_ptr(projection_matrix));

  solid_shader->Use();
  glUniformMatrix4fv(solid_projection, 1, GL_FALSE,
                     glm::value_ptr(projection_matrix));

  combine_texture_shader->Use();
  glUniformMatrix4fv(combine_texture_projection, 1, GL_FALSE,
                     glm::value_ptr(projection_matrix));

  dashed_shader->Use();
  glUniformMatrix4fv(dashed_projection, 1, GL_FALSE,
                     glm::value_ptr(projection_matrix));

  circle_outline_shader->Use();
  glUniformMatrix4fv(circle_outline_projection, 1, GL_FALSE,
                     glm::value_ptr(projection_matrix));

  filled_circle_shader->Use();
  glUniformMatrix4fv(filled_circle_projection, 1, GL_FALSE,
                     glm::value_ptr(projection_matrix));

  round_line_shader->Use();
  glUniformMatrix4fv(round_line_projection, 1, GL_FALSE,
                     glm::value_ptr(projection_matrix));

  if (hillshade_shader != nullptr) {
    hillshade_shader->Use();
    glUniformMatrix4fv(hillshade_projection, 1, GL_FALSE,
                       glm::value_ptr(projection_matrix));
  }
}

void
OpenGL::UpdateShaderTranslate() noexcept
{
  const FloatPoint2D t(translate);

  solid_shader->Use();
  glUniform2f(solid_translate, t.x, t.y);

  texture_shader->Use();
  glUniform2f(texture_translate, t.x, t.y);

  invert_shader->Use();
  glUniform2f(invert_translate, t.x, t.y);

  alpha_fix_color_shader->Use();
  glUniform2f(alpha_fix_color_translate, t.x, t.y);

  combine_texture_shader->Use();
  glUniform2f(combine_texture_translate, t.x, t.y);

  dashed_shader->Use();
  glUniform2f(dashed_translate, t.x, t.y);

  circle_outline_shader->Use();
  glUniform2f(circle_outline_translate, t.x, t.y);

  filled_circle_shader->Use();
  glUniform2f(filled_circle_translate, t.x, t.y);

  round_line_shader->Use();
  glUniform2f(round_line_translate, t.x, t.y);

  if (hillshade_shader != nullptr) {
    hillshade_shader->Use();
    glUniform2f(hillshade_translate, t.x, t.y);
  }
}
