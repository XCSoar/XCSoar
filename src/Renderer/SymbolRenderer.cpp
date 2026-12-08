// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SymbolRenderer.hpp"
#include "Math/Angle.hpp"
#include "ui/canvas/Canvas.hpp"

#include <algorithm>
#include <cmath>

namespace {

[[gnu::pure]]
unsigned
MinDimension(const PixelRect &rc) noexcept
{
  return std::min(rc.GetWidth(), rc.GetHeight());
}

/** One fifth of the shorter rc side; used for arrows and bar symbols. */
[[gnu::pure]]
unsigned
DrawSize(const PixelRect &rc, unsigned max_draw_size) noexcept
{
  unsigned size = std::max(1u, MinDimension(rc) / 5);
  if (max_draw_size > 0)
    size = std::min(size, max_draw_size);

  return size;
}

/**
 * Horizontal bar half-extents (WithMargin size).
 * @param min_dim_for_width if non-zero, bar is 75% of this (menu icon)
 */
[[gnu::pure]]
PixelSize
BarMargin(unsigned draw_size, unsigned min_dim_for_width) noexcept
{
  const unsigned width = min_dim_for_width > 0
    ? std::max(1u, min_dim_for_width * 3 / 8)
    : draw_size;
  return {width, std::max(1u, draw_size / 3)};
}

void
DrawBarAt(Canvas &canvas, PixelPoint center, PixelSize margin) noexcept
{
  canvas.DrawRectangle(PixelRect{center}.WithMargin(margin));
}

/** Filled arm between two nodes.  The brush is already selected. */
void
DrawArm(Canvas &canvas, PixelPoint a, PixelPoint b, int half) noexcept
{
  const int dx = b.x - a.x;
  const int dy = b.y - a.y;
  const int len = std::max(1, (int)std::lround(std::hypot(dx, dy)));
  const int px = -dy * half / len;
  const int py = dx * half / len;
  if (px == 0 && py == 0)
    return;

  const BulkPixelPoint arm[] = {
    {a.x + px, a.y + py},
    {a.x - px, a.y - py},
    {b.x - px, b.y - py},
    {b.x + px, b.y + py},
  };
  canvas.DrawPolygon(arm, 4);
}

} // namespace

void
SymbolRenderer::DrawArrow(Canvas &canvas, PixelRect rc,
                          Direction direction,
                          unsigned max_draw_size) noexcept
{
  assert(direction == UP || direction == DOWN ||
         direction == LEFT || direction == RIGHT);

  const unsigned size = DrawSize(rc, max_draw_size);
  const auto center = rc.GetCenter();
  BulkPixelPoint arrow[3];

  if (direction == LEFT || direction == RIGHT) {
    arrow[0].x = center.x + (direction == LEFT ? size : -size);
    arrow[0].y = center.y + size;
    arrow[1].x = center.x + (direction == LEFT ? -size : size);
    arrow[1].y = center.y;
    arrow[2].x = center.x + (direction == LEFT ? size : -size);
    arrow[2].y = center.y - size;
  } else if (direction == UP || direction == DOWN) {
    arrow[0].x = center.x + size;
    arrow[0].y = center.y + (direction == UP ? size : -size);
    arrow[1].x = center.x;
    arrow[1].y = center.y + (direction == UP ? -size : size);
    arrow[2].x = center.x - size;
    arrow[2].y = center.y + (direction == UP ? size : -size);
  }

  canvas.DrawTriangleFan(arrow, 3);
}

void
SymbolRenderer::DrawSign(Canvas &canvas, PixelRect rc, bool plus,
                         unsigned max_draw_size) noexcept
{
  if (MinDimension(rc) == 0)
    return;

  const unsigned draw_size = DrawSize(rc, max_draw_size);
  const auto center = rc.GetCenter();
  const PixelSize margin = BarMargin(draw_size, 0);

  DrawBarAt(canvas, center, margin);

  if (plus)
    DrawBarAt(canvas, center, {margin.height, margin.width});
}

void
SymbolRenderer::DrawHamburger(Canvas &canvas, PixelRect rc) noexcept
{
  const unsigned min_dim = MinDimension(rc);
  if (min_dim == 0)
    return;

  const unsigned draw_size = DrawSize(rc, 0);
  const auto center = rc.GetCenter();
  const PixelSize margin = BarMargin(draw_size, min_dim);
  const int step = int(2 * margin.height + std::max(1u, draw_size / 3));

  DrawBarAt(canvas, {center.x, center.y - step}, margin);
  DrawBarAt(canvas, center, margin);
  DrawBarAt(canvas, {center.x, center.y + step}, margin);
}

void
SymbolRenderer::DrawBolt(Canvas &canvas, PixelRect rc) noexcept
{
  const unsigned min_dim = MinDimension(rc);
  if (min_dim == 0)
    return;

  /* Material-style lightning bolt (filled zigzag), sized like the
     hamburger icon so it reads clearly on map overlay buttons. */
  const int s = int(std::max(1u, min_dim * 3 / 8));
  const auto c = rc.GetCenter();

  const BulkPixelPoint bolt[] = {
    {c.x + s * 2 / 10, c.y - s},
    {c.x - s * 5 / 10, c.y + s / 10},
    {c.x - s / 10, c.y + s / 10},
    {c.x - s * 2 / 10, c.y + s},
    {c.x + s * 5 / 10, c.y - s / 10},
    {c.x + s / 10, c.y - s / 10},
  };

  canvas.DrawPolygon(bolt, 6);
}

void
SymbolRenderer::DrawShare(Canvas &canvas, PixelRect rc) noexcept
{
  const unsigned min_dim = MinDimension(rc);
  if (min_dim == 0)
    return;

  /* Material share icon on a 24-grid.  The glyph is 20 units
     tall, so dividing by 40 leaves about half the button as
     margin around it. */
  const int u = std::max(1, int(min_dim) / 40);
  const auto c = rc.GetCenter();
  const PixelPoint left{c.x - 6 * u, c.y};
  const PixelPoint upper{c.x + 6 * u, c.y - 7 * u};
  const PixelPoint lower{c.x + 6 * u, c.y + 7 * u};
  const unsigned radius = std::max(2u, unsigned(3 * u));
  const int half = std::max(1, u);

  DrawArm(canvas, left, upper, half);
  DrawArm(canvas, left, lower, half);
  canvas.DrawCircle(left, radius);
  canvas.DrawCircle(upper, radius);
  canvas.DrawCircle(lower, radius);
}

void
SymbolRenderer::DrawRotate(Canvas &canvas, PixelRect rc) noexcept
{
  const unsigned min_dim = MinDimension(rc);
  if (min_dim == 0)
    return;

  /* Same box as the bolt.  The old bitmap's head is twice as
     wide as it is long, and that width is the ring's radius. */
  const int s = int(std::max(1u, min_dim * 3 / 8));
  const auto c = rc.GetCenter();
  const unsigned outer = std::max(2u, unsigned(s * 3 / 4));
  const unsigned thick = std::max(1u, outer / 4);
  const unsigned inner = outer - thick;
  const unsigned mid = (outer + inner) / 2;
  const unsigned half = std::max(1u, outer / 2);

  /* 0° is up, clockwise.  The head is on the top and points left. */
  canvas.DrawAnnulus(c, inner, outer,
                     Angle::Zero(), Angle::Degrees(300));

  const BulkPixelPoint arrow[] = {
    {c.x - int(half), c.y - int(mid)},
    {c.x, c.y - int(mid + half)},
    {c.x, c.y - int(mid > half ? mid - half : 0)},
  };
  canvas.DrawPolygon(arrow, 3);
}

void
SymbolRenderer::DrawIcon(Canvas &canvas, PixelRect rc, Icon icon) noexcept
{
  if (rc.IsEmpty()) return;

  const int s = int(MinDimension(rc) / 3);
  if (s < 2) return;

  const auto [x, y] = rc.GetCenter();
  const int stroke  = std::max(1, s / 4);

  switch (icon) {
  case Icon::PLAY: {
    /* Same box as the stop square, shifted right by a third of its
       half width so the triangle looks centred. */
    const int half = int(DrawSize(rc, 0));
    const int left = x - half + half / 3;
    const BulkPixelPoint triangle[] = {
      {left, y - half},
      {left + 2 * half, y},
      {left, y + half},
    };
    canvas.DrawTriangleFan(triangle, 3);
    break;
  }
  case Icon::PAUSE: {
    /* Same box as play and stop; keep the old bar proportions
       (width 3/4, gap 1/2 of the half extent). */
    const int half = int(DrawSize(rc, 0));
    const int thick = std::max(1, half / 4);
    canvas.DrawRectangle({x - half, y - half, x - thick, y + half});
    canvas.DrawRectangle({x + thick, y - half, x + half, y + half});
    break;
  }
  case Icon::STOP: {
    /* A filled square needs less height to match the play triangle. */
    const unsigned half = DrawSize(rc, 0);
    DrawBarAt(canvas, {x, y}, {half, half});
    break;
  }
  case Icon::REFRESH:
    DrawRotate(canvas, rc);
    break;
  case Icon::FILTER: {
    const BulkPixelPoint funnel[] = {
      {x - s, y - s},
      {x + s, y - s},
      {x + stroke, y},
      {x + stroke, y + s - stroke},
      {x - stroke, y + s},
      {x - stroke, y},
    };
    canvas.DrawPolygon(funnel, 6);
    break;
  }
  case Icon::EXPORT: {
    canvas.DrawRectangle({x - s, y - s, x - s + stroke, y + s});
    canvas.DrawRectangle({x - s, y - s, x, y - s + stroke});
    canvas.DrawRectangle({x - s, y + s - stroke, x, y + s});
    canvas.DrawRectangle({x - s / 2, y - stroke, x + s / 2, y + stroke});
    const BulkPixelPoint arrow[] = {
      {x, y - s / 2},
      {x + s, y},
      {x, y + s / 2},
    };
    canvas.DrawTriangleFan(arrow, 3);
    break;
  }
  case Icon::FOLDER:
    canvas.DrawRectangle({x - s, y - s / 2, x + s, y + s * 3 / 4});
    canvas.DrawRectangle({x - s, y - s, x, y - s / 2});
    break;
  case Icon::NONE:
  case Icon::COUNT:
    break;
  }
}
