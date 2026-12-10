// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Gauge/TaskView.hpp"
#include "ui/canvas/Canvas.hpp"
#include "Projection/ChartProjection.hpp"
#include "Renderer/BackgroundRenderer.hpp"
#include "Renderer/AirspaceRenderer.hpp"
#include "Renderer/OZRenderer.hpp"
#include "Renderer/TaskPointRenderer.hpp"
#include "Renderer/TaskRenderer.hpp"
#include "Renderer/FAITriangleAreaRenderer.hpp"
#include "Renderer/MapScaleRenderer.hpp"
#include "Look/AirspaceLook.hpp"
#include "Engine/Task/Ordered/OrderedTask.hpp"
#include "Engine/Task/Ordered/Points/OrderedTaskPoint.hpp"
#include "Engine/Task/Shapes/FAITriangleTask.hpp"
#include "Engine/Task/Shapes/DMStShapeRules.hpp"
#include "Look/TaskLook.hpp"
#include "Look/MapLook.hpp"
#include "MapSettings.hpp"
#include "util/StaticArray.hxx"

#ifndef ENABLE_OPENGL
#include "ui/canvas/BufferCanvas.hpp"
#else
#include "ui/canvas/opengl/Scope.hpp"
#include "ui/canvas/opengl/Scissor.hpp"
#endif

[[gnu::pure]]
static bool
IsFAITriangleApplicable(TaskFactoryType factory)
{
  switch (factory) {
  case TaskFactoryType::FAI_GENERAL:
  case TaskFactoryType::FAI_TRIANGLE:
  case TaskFactoryType::FAI_GOAL:
  case TaskFactoryType::RACING:
  case TaskFactoryType::MIXED:
  case TaskFactoryType::TOURING:
  case TaskFactoryType::DMST:
    return true;

  case TaskFactoryType::FAI_OR:
  case TaskFactoryType::MAT:
  case TaskFactoryType::AAT:
    return false;

  case TaskFactoryType::COUNT:
    gcc_unreachable();
  }

  gcc_unreachable();
}

[[gnu::pure]]
static bool
IsFAITriangleApplicable(const OrderedTask &task)
{
  if (!IsFAITriangleApplicable(task.GetFactoryType()))
    return false;

  /* the triangle of three turn points does not depend on the start,
     so alternative starts do not matter; a DMSt quadrilateral with
     the start as a corner gets none, as the summary names it so */
  if (FAITriangleValidator::HasThreeTurnPoints(task))
    return !DMStShapeRules::IsTaskQuadrilateral(task, 0);

  /* the start is a corner here: an alternative start would move it */
  return !task.HasOptionalStarts() &&
    task.TaskSize() >= 2 && task.TaskSize() <= 4;
}

static void
RenderFAISectors(Canvas &canvas, const WindowProjection &projection,
                 const OrderedTask &task)
{
  const FAITriangleSettings &settings =
    task.GetOrderedTaskSettings().fai_triangle;

  /* the corners, the first one again at the end if closed; with
     three turn points, the triangle is the one of the turn points */
  StaticArray<GeoPoint, 4> corners;
  if (task.TaskSize() == 5) {
    for (unsigned i = 1; i <= 3; ++i)
      corners.push_back(task.GetPoint(i).GetLocation());
    corners.push_back(corners.front());
  } else {
    for (unsigned i = 0; i < task.TaskSize(); ++i)
      corners.push_back(task.GetPoint(i).GetLocation());
  }

  const unsigned end = corners.size() - 1;

  for (unsigned i = 0; i != end; ++i)
    RenderFAISector(canvas, projection, corners[i], corners[i + 1],
                    true, settings);

  for (unsigned i = 0; i != end; ++i)
    RenderFAISector(canvas, projection, corners[i], corners[i + 1],
                    false, settings);
}

void
PaintTask(Canvas &canvas, const WindowProjection &projection,
          const OrderedTask &task,
          const GeoPoint &location,
          const MapSettings &settings_map,
          const TaskLook &task_look,
          const AirspaceLook &airspace_look,
          const RasterTerrain *terrain, const Airspaces *airspaces,
          bool fai_sectors,
          int highlight_index)
{
  assert(!task.IsEmpty());

  BackgroundRenderer background;
  background.SetTerrain(terrain);
  background.Draw(canvas, projection, settings_map.terrain);

  if (airspaces != NULL) {
    AirspaceRenderer airspace_renderer(airspace_look);
    airspace_renderer.SetAirspaces(airspaces);

#ifndef ENABLE_OPENGL
    BufferCanvas stencil_canvas;
    stencil_canvas.Create(canvas);
#endif

    airspace_renderer.Draw(canvas,
#ifndef ENABLE_OPENGL
                           stencil_canvas,
#endif
                           projection, settings_map.airspace);
  }

#ifdef ENABLE_OPENGL
  /* desaturate the map background, to focus on the task */
  canvas.FadeToWhite(0xc0);
#endif

  if (fai_sectors && IsFAITriangleApplicable(task)) {
    static constexpr Color fill_color = COLOR_YELLOW;
#ifdef ENABLE_OPENGL
    const ScopeAlphaBlend alpha_blend;
#endif

    canvas.Select(Brush(fill_color.WithAlpha(40)));
    canvas.Select(Pen(1, COLOR_BLACK.WithAlpha(80)));
    RenderFAISectors(canvas, projection, task);
  }

  OZRenderer ozv(task_look, airspace_look, settings_map.airspace);
  TaskPointRenderer tpv(canvas, projection, task_look,
                        task.GetTaskProjection(),
                        ozv, false,
                        TaskPointRenderer::TargetVisibility::NONE,
                        location);
  TaskRenderer dv(tpv, projection.GetScreenBounds());
  dv.Draw(task);

  // highlight a task point
  if (highlight_index >= 0 && highlight_index < (int) task.TaskSize()) {
    /* TODO: clumsy way of highlighting. maybe it should be done by
     *       painting the task point with a different pen and brush,
     *       e.g. red, 4px wide
     */
    auto pt = projection.GeoToScreen(task.GetPoint(highlight_index).
                                     GetLocation());
    canvas.Select(task_look.highlight_pen);
    canvas.DrawLine(pt.At(-7, -7), pt.At(7, 7));
    canvas.DrawLine(pt.At(7, -7), pt.At(-7, 7));
  }
}

void
PaintTask(Canvas &canvas, const PixelRect &rc, const OrderedTask &task,
          const GeoPoint &location,
          const MapSettings &settings_map,
          const TaskLook &task_look,
          const AirspaceLook &airspace_look,
          const OverlayLook &overlay_look,
          const RasterTerrain *terrain, const Airspaces *airspaces,
          bool fai_sectors,
          int highlight_index)
{
  if (task.IsEmpty()) {
    canvas.ClearWhite();
    return;
  }

#ifdef ENABLE_OPENGL
  /* enable clipping */
  GLCanvasScissor scissor(rc);
#endif

  ChartProjection projection(rc, task.GetTaskProjection(), 1);
  PaintTask(canvas, projection, task, location,
            settings_map,
            task_look, airspace_look, terrain, airspaces,
            fai_sectors, highlight_index);

  RenderMapScale(canvas, projection, rc, overlay_look);
}

void
PaintTaskPoint(Canvas &canvas, const PixelRect &rc,
               const OrderedTask &task, const OrderedTaskPoint &point,
               const GeoPoint &location,
               const MapSettings &settings_map, const TaskLook &task_look,
               const AirspaceLook &airspace_look,
               const OverlayLook &overlay_look,
               const RasterTerrain *terrain, const Airspaces *airspaces,
               int highlight_index)
{
#ifdef ENABLE_OPENGL
  /* enable clipping */
  GLCanvasScissor scissor(rc);
#endif

  ChartProjection projection(rc, point);
  PaintTask(canvas, projection, task, location,
            settings_map,
            task_look, airspace_look, terrain, airspaces,
            false, highlight_index);

  RenderMapScale(canvas, projection, rc, overlay_look);
}
