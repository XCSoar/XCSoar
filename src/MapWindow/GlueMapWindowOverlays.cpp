// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "GlueMapWindow.hpp"
#include "Look/MapLook.hpp"
#include "ui/canvas/Icon.hpp"
#include "Language/Language.hpp"
#include "Screen/Layout.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "Engine/Task/TaskManager.hpp"
#include "Engine/Task/Ordered/OrderedTask.hpp"
#include "Renderer/TextInBox.hpp"
#include "Look/Colors.hpp"
#include "Asset.hpp"
#include "Hardware/PowerGlobal.hpp"
#ifdef HAVE_BATTERY
#include "Hardware/PowerInfo.hpp"
#endif
#include "Weather/Rasp/RaspRenderer.hpp"
#include "Formatter/UserUnits.hpp"
#include "Formatter/UserGeoPointFormatter.hpp"
#include "UIState.hpp"
#include "Interface.hpp"
#include "Renderer/FinalGlideBarRenderer.hpp"
#include "Terrain/RasterTerrain.hpp"
#include "util/Macros.hpp"
#include "Math/Util.hpp"
#include "util/StringAPI.hxx"
#include "Look/GestureLook.hpp"
#include "Renderer/GestureRenderer.hpp"
#include "Input/InputEvents.hpp"
#include "Renderer/MapScaleRenderer.hpp"
#include "Renderer/CompassRenderer.hpp"
#include "Components.hpp"
#include "BackendComponents.hpp"
#include "Replay/Replay.hpp"
#include "ui/canvas/Pen.hpp"
#include "ui/canvas/Brush.hpp"

#include <cassert>

#ifdef ENABLE_OPENGL
#include "Asset.hpp"
#include "Hardware/CPU.hpp"
#include "ui/canvas/opengl/Scope.hpp"
#endif

#include <algorithm> // for std::clamp()
#include <optional>

#if DEBUG_ALL_MAP_OVERLAYS
#include "Engine/Task/Stats/ElementStat.hpp"
#include "Engine/GlideSolvers/GlideResult.hpp"
#include "NMEA/Derived.hpp"
#include "NMEA/MoreData.hpp"
#include "time/Stamp.hpp"

#include <cmath>

/*
 * Feeds the bar renderers synthetic data so every overlay is on screen
 * at once and each bar reaches its full extent in both directions.
 */
[[gnu::pure]]
static DerivedInfo
DebugFinalGlideData(DerivedInfo calculated) noexcept
{
  /* The renderer bails out without a valid task.  ±468 m drives the
     two bars to opposite ends of the range, so both clipping arrows
     show; mc0 must be valid, or only the upward bar is drawn. */
  ElementStat &total = calculated.task_stats.total;

  calculated.task_stats.task_valid = true;
  total.solution_remaining.validity = GlideResult::Validity::OK;
  total.solution_remaining.altitude_difference = 468;
  total.solution_remaining.pure_glide_altitude_difference = 468;
  total.solution_mc0.validity = GlideResult::Validity::OK;
  total.solution_mc0.altitude_difference = -468;
  total.solution_mc0.pure_glide_altitude_difference = -468;

  return calculated;
}

/**
 * A wavy climb from 500 m to about 2 km so the thermal profile has
 * visible shape without a real flight.
 */
[[gnu::pure]]
static DerivedInfo
DebugThermalBandData(DerivedInfo calculated) noexcept
{
  auto &band = calculated.thermal_encounter_band;
  band.Reset();

  TimeStamp t{FloatDuration{100}};
  double h = 500;
  band.AddSample(t, h);

  for (unsigned i = 1; i <= 36; ++i) {
    const double w = 1.5 + 1.8 * std::sin(i * 0.35)
      + 0.6 * std::sin(i * 0.11);
    const double dh = 45;
    t += FloatDuration{dh / std::max(0.4, w)};
    h += dh;
    band.AddSample(t, h);
  }

  calculated.common_stats.height_min_working = 500;
  calculated.common_stats.height_max_working = h;
  return calculated;
}

[[gnu::pure]]
static MoreData
DebugThermalBandBasic(MoreData basic) noexcept
{
  /* mid-band altitude so the MC tick sits in the profile */
  basic.gps_altitude = 1200;
  basic.gps_altitude_available.Update(basic.clock);
  basic.nav_altitude = 1200;
  return basic;
}
#endif

/**
 * The bearing difference shown at the top of the map, or nothing
 * while it is hidden, when the Bearing difference InfoBox shows
 * dashes.  The gesture label asks with the UI thread's data, the map
 * with its own copy.
 */
[[gnu::pure]]
static std::optional<Angle>
ShownBearingDifference(const MapSettings &settings, const NMEAInfo &basic,
                       const TaskStats &task_stats) noexcept
{
  if (!settings.bearing_difference_enabled)
    return std::nullopt;

  const GeoVector &vector_remaining = task_stats.current_leg.vector_remaining;
  if (!basic.track_available || !task_stats.task_valid ||
      !vector_remaining.IsValid() || vector_remaining.distance <= 10)
    return std::nullopt;

  return vector_remaining.bearing - basic.track;
}

[[gnu::pure]]
static int
BearingDifferenceTop(const MapHudLayout &layout) noexcept
{
  return layout.top_right.top + int(Layout::GetTextPadding());
}

void
GlueMapWindow::DrawGesture(Canvas &canvas) const noexcept
{
  const char *gesture = nullptr;
  if (gestures.HasPoints()) {
    gesture = gestures.GetGesture();
    const bool valid = gesture == nullptr || InputEvents::IsGesture(gesture);

    GestureRenderer::Draw(canvas, gesture_look, gestures.GetPoints(), valid);
  } else if (!DEBUG_ALL_MAP_OVERLAYS)
    return;

  /* name the action which lifting the finger now would trigger */
  const char *label = gesture != nullptr
    ? InputEvents::GetGestureLabel(gesture)
    : nullptr;
  if (label == nullptr) {
    if (!DEBUG_ALL_MAP_OVERLAYS)
      return;
    label = "Gesture";
  }

  canvas.Select(*look.overlay.overlay_font);

  /* the same area as the compass and the map scale, so the label
     stays clear of the system bars, the cutout and the InfoBoxes
     when the map reaches past them */
  const PixelRect rc = GetHudRect();

  TextInBoxMode mode;
  mode.shape = LabelShape::OUTLINED;
  mode.align = TextInBoxMode::Alignment::CENTER;
  mode.move_in_view = true;

  int top = rc.top + Layout::Scale(12);
  if (DEBUG_ALL_MAP_OVERLAYS ||
      (IsNearSelf() &&
       ShownBearingDifference(CommonInterface::GetMapSettings(),
                              CommonInterface::Basic(),
                              CommonInterface::Calculated().task_stats)))
    top = std::max(top, BearingDifferenceTop(GetHudLayout()) +
                   int(look.overlay.value_font.GetHeight() +
                       Layout::GetTextPadding()));

  TextInBox(canvas, label, {rc.GetCenter().x, top},
            mode, rc);
}

/**
 * How long the page indicator is visible after a page switch,
 * including #PAGE_INDICATOR_FADE_DURATION.
 */
static constexpr std::chrono::milliseconds PAGE_INDICATOR_DURATION{2000};

/**
 * How long the page indicator takes to fade out.
 */
static constexpr std::chrono::milliseconds PAGE_INDICATOR_FADE_DURATION{300};

/**
 * Does the page indicator fade out, or does it just disappear?  Each
 * step of the fade repaints the map window, which a slow CPU would
 * only stutter through, and e-paper would only show ghosting.
 */
[[gnu::pure]]
static bool
PageIndicatorFades() noexcept
{
#ifdef ENABLE_OPENGL
  return !HasEPaper() && !IsSlowCPU();
#else
  return false;
#endif
}

void
GlueMapWindow::DrawPageIndicator(Canvas &canvas) const noexcept
{
  unsigned n_pages = page_indicator_count;
  unsigned current = page_indicator_index;
  if (DEBUG_ALL_MAP_OVERLAYS) {
    /* stay visible, with a sample row when this page has no neighbours */
    if (n_pages < 2 || current >= n_pages) {
      n_pages = 4;
      current = 1;
    }
  } else if (n_pages < 2 || current >= n_pages)
    return;

  uint8_t opacity = 0xff;
  if (!DEBUG_ALL_MAP_OVERLAYS) {
    const auto remaining = PAGE_INDICATOR_DURATION -
      (std::chrono::steady_clock::now() - page_indicator_time);
    if (remaining <= remaining.zero())
      return;

    if (PageIndicatorFades() && remaining < PAGE_INDICATOR_FADE_DURATION)
      opacity = uint8_t(0xff * (std::chrono::duration<double>(remaining) /
                                PAGE_INDICATOR_FADE_DURATION));
  }

  const Color color = ColorWithAlpha(COLOR_BLACK, opacity);

  /* dots of about 2.5 mm, 1.8 mm apart */
  const unsigned dot = Layout::VptScale(7);
  const unsigned gap = Layout::VptScale(5);
  const unsigned height = dot + 2 * Layout::VptScale(5);

  const unsigned side = Layout::GetTextPadding();
  const unsigned width = n_pages * dot + (n_pages - 1) * gap + 2 * side;

  /* bottom centre of the HUD, as far from its bottom as the gesture
     label is from its top (see DrawGesture()); the map scale is on
     the left, the flight mode icon on the right */
  const PixelRect rc = GetHudRect();
  PixelRect indicator;
  indicator.left = rc.GetCenter().x - int(width / 2);
  indicator.right = indicator.left + int(width);
  indicator.bottom = rc.bottom - int(bottom_margin) -
    (Layout::Scale(12) - int(Layout::GetTextPadding()));
  indicator.top = indicator.bottom - int(height);

  DrawRoundedLabel(canvas, indicator, opacity);

#ifdef ENABLE_OPENGL
  const ScopeAlphaBlend alpha_blend;
#endif

  /* the current page is a filled dot, the others are rings: the shape
     tells them apart, not the colour, which works on e-paper, too */
  const unsigned pen_width = Layout::ScaleFinePenWidth(1);
  canvas.Select(Pen(pen_width, color));
  const Brush brush(color);

  const unsigned radius = (dot - pen_width) / 2;
  PixelPoint center{indicator.left + int(side + dot / 2),
                    indicator.GetCenter().y};

  for (unsigned i = 0; i < n_pages; ++i) {
    if (i == current)
      canvas.Select(brush);
    else
      canvas.SelectHollowBrush();

    canvas.DrawCircle(center, radius);
    center.x += int(dot + gap);
  }
}

void
GlueMapWindow::OnPageIndicatorTimer() noexcept
{
  const auto remaining = PAGE_INDICATOR_DURATION -
    (std::chrono::steady_clock::now() - page_indicator_time);

  if (remaining <= remaining.zero()) {
    /* remove the page indicator */
    PaintWindow::Invalidate();
    return;
  }

  using Duration = std::chrono::steady_clock::duration;
  const Duration fade = PageIndicatorFades()
    ? Duration{PAGE_INDICATOR_FADE_DURATION}
    : Duration::zero();

  if (remaining > fade) {
    /* keep it until it starts fading out (or disappears) */
    page_indicator_timer.Schedule(remaining - fade);
    return;
  }

  /* one step of the fade */
  PaintWindow::Invalidate();
  page_indicator_timer.Schedule(std::min<Duration>(
    remaining, std::chrono::milliseconds{40}));
}

void
GlueMapWindow::DrawCrossHairs(Canvas &canvas) const noexcept
{
  if (!render_projection.IsValid())
    return;

  canvas.Select(look.overlay.crosshair_pen);

  const auto center = render_projection.GetScreenOrigin();

  auto FullLength = Layout::FastScale(20);
  auto HalfLength = Layout::FastScale(10);
  auto EdgeLength = Layout::FastScale(30);

  // Edges
  canvas.DrawLine(center.At(FullLength, FullLength), center.At(HalfLength, FullLength));
  canvas.DrawLine(center.At(FullLength, FullLength), center.At(FullLength, HalfLength));

  canvas.DrawLine(center.At(-FullLength, FullLength), center.At(-HalfLength, FullLength));
  canvas.DrawLine(center.At(-FullLength, FullLength), center.At(-FullLength, HalfLength));

  canvas.DrawLine(center.At(-FullLength, -FullLength), center.At(-HalfLength, -FullLength));
  canvas.DrawLine(center.At(-FullLength, -FullLength), center.At(-FullLength, -HalfLength));

  canvas.DrawLine(center.At(FullLength, -FullLength), center.At(FullLength, -HalfLength));
  canvas.DrawLine(center.At(FullLength, -FullLength), center.At(HalfLength, -FullLength));

  // Crosshair
  canvas.Select(look.overlay.crosshair_pen_alias);
  canvas.DrawLine(center.At(0, -EdgeLength), center.At(0, -HalfLength));
  canvas.DrawLine(center.At(0, EdgeLength), center.At(0, HalfLength));

  canvas.DrawLine(center.At(-EdgeLength, 0), center.At(-HalfLength, 0));
  canvas.DrawLine(center.At(EdgeLength, 0), center.At(HalfLength, 0));

}

void
GlueMapWindow::DrawPanInfo(Canvas &canvas,
                           const MapHudLayout &layout) const noexcept
{
  if (!render_projection.IsValid())
    return;

  GeoPoint location = render_projection.GetGeoLocation();

  TextInBoxMode mode;
  mode.shape = LabelShape::OUTLINED;
  mode.align = TextInBoxMode::Alignment::RIGHT;

  const Font &font = *look.overlay.overlay_font;
  canvas.Select(font);

  unsigned height = font.GetHeight();
  const PixelRect &rc = layout.top_right;
  PixelPoint p = layout.GetPanInfoOrigin(compass_visible);

  if (terrain) {
    TerrainHeight elevation = terrain->GetTerrainHeight(location);
    if (!elevation.IsSpecial()) {
      StaticString<64> elevation_long;
      elevation_long.Format("%s: %s", _("Elevation"),
                            FormatUserAltitude(elevation.GetValue()).c_str());

      TextInBox(canvas, elevation_long, p, mode, rc);

      p.y += height;
    }
  }

  char buffer[256];
  FormatGeoPoint(location, buffer, ARRAY_SIZE(buffer), '\n');

  char *start = buffer;
  while (true) {
    auto *newline = StringFind(start, '\n');
    if (newline != nullptr)
      *newline = '\0';

    TextInBox(canvas, start, p, mode, rc);

    p.y += height;

    if (newline == nullptr)
      break;

    start = newline + 1;
  }

  /* RASP field value at the panned location, analogous to the "map
     items at this location" dialog. */
  if (rasp_renderer && rasp_renderer->IsInside(location)) {
    const char *label = rasp_renderer->GetLabel();
    if (label != nullptr && *label != '\0') {
      const auto value = FormatRaspValue(rasp_renderer->GetValueAt(location));

      StaticString<128> rasp_line;
      if (value.empty())
        rasp_line = label;
      else
        rasp_line.Format("%s: %s", label, value.c_str());

      TextInBox(canvas, rasp_line, p, mode, rc);

      p.y += height;
    }
  }
}

static void
AddLabel(MapLabelList &list, const char *text,
        const MaskedIcon *icon = nullptr,
        Color fill = COLOR_WHITE) noexcept
{
  if (!list.checked_append({text, icon, fill}))
    assert(false);
}

static unsigned
ContourSpacingMeters(const MapWindowProjection &projection,
                     const MapSettings &settings,
                     const BackgroundRenderer &background) noexcept
{
  const auto &terrain = settings.terrain;
  if (projection.IsValid() &&
      terrain.enable && terrain.contours != Contours::OFF &&
      background.AreContoursVisible())
    return background.GetContourSpacing();
  return 0;
}

/**
 * Simulator or replay text for the lower left. The speed text lives
 * in @p text. False when neither is active.
 */
static bool
FormatSimulatorLabel(StaticString<32> &text, MapLabel &label,
                     const NMEAInfo &basic,
                     const MapLook &map_look) noexcept
{
  if (basic.gps.replay) {
    if (backend_components != nullptr &&
        backend_components->replay != nullptr)
      text.Format("%s %.0fx", _("Replay"),
                  backend_components->replay->GetTimeScale());
    else
      text = _("Replay");
    label = {text.c_str(), &map_look.replay_icon, COLOR_WHITE};
    return true;
  }

  if (!basic.gps.simulator)
    return false;

  label = {_("Sim"), &map_look.simulator_icon, COLOR_WHITE};
  return true;
}

static void
DrawMapLabels(Canvas &canvas, const Font &font,
             const MapHudLayout &layout,
             const MapLabelList &list,
             bool outlined) noexcept
{
  const PixelRect &area = layout.bottom;
  int bottom = area.bottom - int(layout.scale_title_clearance);
  const int gap = int(Layout::GetTextPadding());

  for (const MapLabel &item : list)
    bottom = DrawMapLabel(canvas, font, area.left, bottom, item,
                          outlined).top - gap;
}

void
GlueMapWindow::DrawWarnings(Canvas &canvas,
                            const MapHudLayout &layout,
                            bool faults) const noexcept
{
  MapLabelList list;
  /* the replay line must outlive DrawMapLabels() */
  StaticString<32> mode_text;
  MapLabel mode_label;
  const NMEAInfo &basic = Basic();

  /* first entry is the bottom: error, then warning, then condition */
  if (faults && (!basic.alive || DEBUG_ALL_MAP_OVERLAYS))
    AddLabel(list, _("GPS not connected"), &look.no_gps_icon,
            COLOR_AIRSPACE_WARNING_INSIDE);

  if (faults &&
      (!GetComputerSettings().polar.glide_polar_task.IsValid() ||
       DEBUG_ALL_MAP_OVERLAYS))
    AddLabel(list, _("No polar"), &look.plane_icon,
            COLOR_AIRSPACE_WARNING_NEAR);

  /* a connected GPS can still have no position; a dead one is only
     the error, not a second warning */
  if (faults &&
      ((basic.alive && !basic.location_available) ||
       DEBUG_ALL_MAP_OVERLAYS))
    AddLabel(list, _("GPS waiting for fix"), &look.waiting_for_fix_icon,
            COLOR_AIRSPACE_WARNING_NEAR);

#ifdef HAVE_BATTERY
  /* same 10% as BatteryTimer, and only while running on battery */
  const auto percent = Power::global_info.battery.remaining_percent;
  const bool low =
    Power::global_info.external.status ==
    Power::ExternalInfo::Status::OFF &&
    percent && *percent > 0 && *percent < 10;
#else
  /* this desktop file has no host-battery readout */
  constexpr bool low = false;
#endif
  if (faults && (low || DEBUG_ALL_MAP_OVERLAYS))
    AddLabel(list, _("Battery low"), &look.battery_icon,
            COLOR_AIRSPACE_WARNING_NEAR);

  /* a pressure sensor without a QNH: no barometric altitude can be
     computed, so navigation falls back to GPS altitude */
  const auto &computer_settings = GetComputerSettings();
  if (faults &&
      (((basic.static_pressure_available ||
         basic.pressure_altitude_available) &&
        !computer_settings.pressure_available &&
        computer_settings.features.nav_baro_altitude_enabled) ||
       DEBUG_ALL_MAP_OVERLAYS))
    AddLabel(list, _("No QNH"), &look.pressure_gauge_icon,
            COLOR_AIRSPACE_WARNING_NEAR);

  if (FormatSimulatorLabel(mode_text, mode_label, basic, look)) {
    const MapLabel auto_zoom{
      C_("Status", "Auto"),
      &look.overlay.auto_zoom_icon,
    };
    const bool on_scale_row = MapScaleHasRoom(
      canvas, render_projection, layout.scale, look.overlay,
      ContourSpacingMeters(render_projection, GetMapSettings(),
                           background),
      GetMapSettings().auto_zoom_enabled ? &auto_zoom : nullptr,
      mode_label);
    /* the scale row drew it when it fits */
    if (!on_scale_row)
      AddLabel(list, mode_label.text, mode_label.icon, mode_label.fill);
  }

  DrawMapLabels(canvas, *look.overlay.overlay_font, layout, list, true);
}

void
GlueMapWindow::DrawFlightMode(Canvas &canvas,
                              const MapHudLayout &layout) const noexcept
{
  const PixelRect &area = layout.bottom;

  int offset = 0;
  const int gap = int(Layout::GetTextPadding());

  // draw flight mode
  const MaskedIcon *bmp;

  if (Calculated().common_stats.task_type == TaskType::ABORT)
    bmp = &look.abort_mode_icon;
  else if (GetDisplayMode() == DisplayMode::CIRCLING)
    bmp = &look.climb_mode_icon;
  else if (GetDisplayMode() == DisplayMode::FINAL_GLIDE)
    bmp = &look.final_glide_mode_icon;
  else
    bmp = &look.cruise_mode_icon;

  offset += int(bmp->GetSize().width);

  const int right = area.right - int(bottom_right_margin);
  bmp->Draw(canvas,
            PixelPoint(right - offset,
                       area.bottom - int(bmp->GetSize().height)));

  // draw flarm status
  if (!GetMapSettings().show_flarm_alarm_level && !DEBUG_ALL_MAP_OVERLAYS)
    // Don't show indicator when the gauge is indicating the traffic anyway
    return;

  const FlarmStatus &flarm = Basic().flarm.status;
  if (!flarm.available) {
    if (!DEBUG_ALL_MAP_OVERLAYS)
      return;

    bmp = &look.traffic_safe_icon;
  } else
    switch (flarm.alarm_level) {
    case FlarmTraffic::AlarmType::NONE:
      bmp = &look.traffic_safe_icon;
      break;
    case FlarmTraffic::AlarmType::LOW:
    case FlarmTraffic::AlarmType::INFO_ALERT:
      bmp = &look.traffic_warning_icon;
      break;
    case FlarmTraffic::AlarmType::IMPORTANT:
    case FlarmTraffic::AlarmType::URGENT:
      bmp = &look.traffic_alarm_icon;
      break;
    };

  offset += int(bmp->GetSize().width) + gap;

  bmp->Draw(canvas,
            PixelPoint(right - offset,
                       area.bottom - int(bmp->GetSize().height)));
}

void
GlueMapWindow::DrawFinalGlide(Canvas &canvas,
                              const MapHudLayout &layout) const noexcept
{
  const GlideSettings &glide_settings = GetComputerSettings().task.glide;
  const PixelRect &area = layout.bottom;

#if DEBUG_ALL_MAP_OVERLAYS
  final_glide_bar_renderer.Draw(canvas, area,
                                DebugFinalGlideData(Calculated()),
                                glide_settings, true);
  return;
#else

  if (GetMapSettings().final_glide_bar_display_mode==FinalGlideBarDisplayMode::OFF)
    return;

  if (GetMapSettings().final_glide_bar_display_mode==FinalGlideBarDisplayMode::AUTO) {
    const TaskStats &task_stats = Calculated().task_stats;
    const ElementStat &total = task_stats.total;
    const GlideResult &solution = total.solution_remaining;
    const GlideResult &solution_mc0 = total.solution_mc0;

    if (!task_stats.task_valid || !solution.IsOk() || !solution_mc0.IsDefined())
      return;

    if (solution_mc0.SelectAltitudeDifference(glide_settings) < -1000 &&
        solution.SelectAltitudeDifference(glide_settings) < -1000)
      return;
  }

  final_glide_bar_renderer.Draw(canvas, area, Calculated(),
                                glide_settings,
                                GetMapSettings().final_glide_bar_mc0_enabled);
#endif
}

void
GlueMapWindow::DrawVario(Canvas &canvas,
                         const MapHudLayout &layout) const noexcept
{
  const GlidePolar &polar = GetComputerSettings().polar.glide_polar_task;
  const PixelRect &area = layout.bottom;

#if DEBUG_ALL_MAP_OVERLAYS
  /* gross and average vario at opposite ends of the ±5 m/s range, so
     both bars reach their full extent in both directions */
  MoreData basic = Basic();
  DerivedInfo calculated = Calculated();
  basic.brutto_vario = basic.filtered_brutto_vario = 5;
  calculated.average = -5;

  vario_bar_renderer.Draw(canvas, area, basic, calculated, polar, true);
#else
  if (!GetMapSettings().vario_bar_enabled)
   return;

  vario_bar_renderer.Draw(canvas, area, Basic(), Calculated(),
                                polar,
                                true); //NOTE: AVG enabled for now, make it configurable ;
#endif
}

/**
 * Fill a chevron with its tip at @p tip, pointing left for @p dir -1
 * and right for +1.
 */
static void
DrawChevron(Canvas &canvas, PixelPoint tip, int dir,
            int size, int thickness) noexcept
{
  const int back = tip.x - dir * size;
  const int inset = -dir * thickness;
  const BulkPixelPoint chevron[] = {
    tip,
    {back, tip.y - size},
    {back + inset, tip.y - size},
    {tip.x + inset, tip.y},
    {back + inset, tip.y + size},
    {back, tip.y + size},
  };
  canvas.DrawPolygon(chevron, ARRAY_SIZE(chevron));
}

void
GlueMapWindow::DrawBearingDifference(Canvas &canvas,
                                     const MapHudLayout &layout) const noexcept
{
#if DEBUG_ALL_MAP_OVERLAYS
  const Angle delta = Angle::Degrees(12);
  const bool inside_oz = false;
#else
  const TaskStats &task_stats = Calculated().task_stats;
  const auto shown = ShownBearingDifference(GetMapSettings(), Basic(),
                                            task_stats);
  if (!shown)
    return;

  const Angle delta = *shown;
  const bool inside_oz = task_stats.inside_oz;
#endif

  const Angle difference = delta.AsDelta();
  const unsigned magnitude = uround(difference.AbsoluteDegrees());
  /* up to 1° is on course: only the chevrons, the same as the "«»"
     of the Bearing difference InfoBox */
  const bool on_course = magnitude <= 1;

  const Font &font = look.overlay.value_font;
  canvas.Select(font);

  StaticString<8> text;
  int text_width = 0;
  if (!on_course) {
    text.Format("%u", magnitude);
    text_width = int(canvas.CalcTextSize(text.c_str()).width);
  }

  const int gap = int(Layout::GetTextPadding());
  const int digit_half_height = int(font.GetCapitalHeight()) / 2;
  const int size = digit_half_height * 9 / 10;
  const int thickness = std::max(2, size * 2 / 5);
  const int step = thickness * 5 / 2;
  const auto tip_offset = [&](int number_width){
    return number_width / 2 + gap + size + thickness;
  };

  /* the number does not move when the side or the digits change:
     the clamp to the button column and the compass uses the widest
     case; where both do not fit, the left edge wins, so that nothing
     is cut off the screen */
  int right = layout.top_right.right;
  if (compass_visible)
    right -= int(CompassRenderer::GetSlotHeight());
  const int half_width =
    tip_offset(int(canvas.CalcTextSize("180").width)) + step;
  const int center_x = std::max(std::min(layout.content.GetCenter().x,
                                         right - half_width),
                                layout.content.left + half_width);
  const int top = BearingDifferenceTop(layout);
  const PixelPoint text_at{center_x - text_width / 2, top};

  const bool alias_raster = LabelUsesAliasRaster();
  /* RenderShadowedText() keeps black ink on e-paper */
  const bool dark = look.overlay.dark_mode && !alias_raster;
  /* green inside the observation zone, as in the InfoBox */
  const bool green = inside_oz && HasColors();
  Color ink = dark ? COLOR_WHITE : COLOR_BLACK;
  if (green)
    ink = dark ? COLOR_INVERSE_GREEN : COLOR_LIGHT_GREEN;

  if (!on_course) {
    RenderShadowedText(canvas, text.c_str(), text_at, dark);
    if (green) {
      canvas.SetTextColor(ink);
      canvas.DrawText(text_at, text.c_str());
    }
  }

  const int mark_y = top + int(font.GetAscentHeight()) -
    digit_half_height;
  const int first_tip = tip_offset(text_width);
  const auto draw_marks = [&]{
    for (const int dir : {-1, 1}) {
      if (!on_course && (dir < 0) != difference.IsNegative())
        continue;

      for (const int offset : {first_tip, first_tip + step})
        DrawChevron(canvas, {center_x + dir * offset, mark_y}, dir,
                    size, thickness);
    }
  };

  /* the same outline as the number */
  if (!alias_raster) {
    const unsigned halo = GetTextHaloWidth(font.GetHeight());
    canvas.Select(Pen(2 * halo, dark ? COLOR_BLACK : COLOR_WHITE));
    canvas.SelectHollowBrush();
    draw_marks();
  }

  canvas.SelectNullPen();
  canvas.Select(Brush(ink));
  draw_marks();
}

void
GlueMapWindow::SetBottomMargin(unsigned margin) noexcept
{
  if (margin == bottom_margin)
    /* no change, don't redraw */
    return;

  bottom_margin = margin;
  QuickRedraw();
}

void
GlueMapWindow::SetTopRightMargin(unsigned margin) noexcept
{
  if (margin == top_right_margin)
    /* no change, don't redraw */
    return;

  top_right_margin = margin;
  QuickRedraw();
}

void
GlueMapWindow::SetBottomRightMargin(unsigned margin) noexcept
{
  if (margin == bottom_right_margin)
    return;

  bottom_right_margin = margin;
  QuickRedraw();
}

MapHudLayout
GlueMapWindow::GetHudLayout(PixelRect hud_rc) const noexcept
{
  return MapHudLayout::Build(
    hud_rc, top_right_margin, bottom_margin,
    CompassRenderer::GetSlotHeight(),
    GetMapScaleAndTitleClearance(*look.overlay.overlay_font),
    bottom_right_margin);
}

void
GlueMapWindow::SetBottomMarginFactor(unsigned margin_factor) noexcept
{
  if (follow_mode != FOLLOW_PAN || Layout::landscape) {
    /* only apply bottom margin in portrait pan mode where
       overlay buttons cover the bottom of the screen */
    SetBottomMargin(0);
    return;
  }

  if (margin_factor == 0) {
    SetBottomMargin(0);
    return;
  }

  PixelRect parent_rect = GetParentClientRect();
  unsigned screen_height = parent_rect.GetHeight();

  SetBottomMargin(screen_height / margin_factor);
}

void
GlueMapWindow::DrawMapScale(Canvas &canvas, const MapHudLayout &layout,
                            const MapWindowProjection &projection) const noexcept
{
  const PixelRect &scale_pos = layout.scale;
  const unsigned contour_spacing_m =
    ContourSpacingMeters(projection, GetMapSettings(), background);

  const Font &font = *look.overlay.overlay_font;
  const MapLabel auto_zoom{
    C_("Status", "Auto"),
    &look.overlay.auto_zoom_icon,
  };
  StaticString<32> mode_text;
  MapLabel mode_label;
  const MapLabel *mode = nullptr;
  if (FormatSimulatorLabel(mode_text, mode_label, Basic(), look))
    mode = &mode_label;
  RenderMapScale(canvas, projection, scale_pos, look.overlay,
                 contour_spacing_m,
                 GetMapSettings().auto_zoom_enabled ? &auto_zoom : nullptr,
                 true, mode);

  if (!projection.IsValid())
    return;

  /* the ballast line must outlive the title row */
  StaticString<32> ballast;
  const bool show_ballast =
    GetComputerSettings().polar.ballast_timer_active;
  if (show_ballast)
    ballast.Format("BALLAST %d LITERS",
                   (int)GetComputerSettings().polar.glide_polar_task
                     .GetBallastLitres());

  const UIState &ui_state = GetUIState();
  const char *page = !ui_state.map_page_label.empty()
    ? ui_state.map_page_label.c_str()
    : ui_state.panel_name.c_str();
  MapLabelList titles;
  if (follow_mode == FOLLOW_PAN)
    AddLabel(titles, "PAN", &look.overlay.pan_icon);

  const char *const labels[] = {
    page,
    ui_state.map_overlay_label.c_str(),
    ui_state.map_bottom_label.c_str(),
    show_ballast ? ballast.c_str() : nullptr,
  };

  for (const char *text : labels)
    if (text != nullptr && *text != '\0')
      AddLabel(titles, text);

  if (titles.empty() && DEBUG_ALL_MAP_OVERLAYS)
    AddLabel(titles, "Map title");

  const int height = int(GetMapScaleBandHeight(font));
  const int gap = int(Layout::GetTextPadding());
  const int bottom = scale_pos.bottom - height - 1 - gap;
  DrawMapLabelRow(canvas, font, scale_pos.left, bottom, titles, true,
                  scale_pos.right);
}

void
GlueMapWindow::DrawThermalEstimate(Canvas &canvas) const noexcept
{
  if (InCirclingMode() && IsNearSelf()) {
    // in circling mode, draw thermal at actual estimated location
    const MapWindowProjection &projection = render_projection;
    const ThermalLocatorInfo &thermal_locator = Calculated().thermal_locator;
    if (thermal_locator.estimate_valid) {
      if (auto p = projection.GeoToScreenIfVisible(thermal_locator.estimate_location)) {
        look.thermal_source_icon.Draw(canvas, *p);
      }
    }
  } else {
    MapWindow::DrawThermalEstimate(canvas);
  }
}

void
GlueMapWindow::RenderTrail(Canvas &canvas,
                           const PixelPoint aircraft_pos) noexcept
{
  TimeStamp min_time;
  switch(GetMapSettings().trail.length) {
  case TrailSettings::Length::OFF:
    return;
  case TrailSettings::Length::LONG:
    min_time = std::max(Basic().time - std::chrono::hours{1}, TimeStamp{});
    break;
  case TrailSettings::Length::SHORT:
    min_time = std::max(Basic().time - std::chrono::minutes{10}, TimeStamp{});
    break;
  case TrailSettings::Length::FULL:
  default:
    min_time = {}; // full
    break;
  }

  /* Trail drift is for thermal centering at near zoom.  At overview
     scales a Full trail shifted by hours of wind looks like a wrong
     ground track (#2835, #709).  GetMapScale 2000 ≈ 16 km short edge. */
  static constexpr double TRAIL_DRIFT_MAX_MAP_SCALE = 2000;

  const bool enable_traildrift =
    GetMapSettings().trail.wind_drift_enabled &&
    InCirclingMode() &&
    render_projection.GetMapScale() <= TRAIL_DRIFT_MAX_MAP_SCALE;

  const auto fade = GetMapSettings().trail.fade;
  /* on a dithered display a faded trail would lose its contrast */
  const bool enable_fade = !IsDithered() &&
    (fade == TrailSettings::Fade::ALWAYS ||
     (fade == TrailSettings::Fade::CIRCLING && InCirclingMode()));

  DrawTrail(canvas, aircraft_pos, min_time, enable_traildrift, enable_fade);
}

void
GlueMapWindow::RenderTrackBearing(Canvas &canvas,
                                  const PixelPoint aircraft_pos) noexcept
{
  DrawTrackBearing(canvas, aircraft_pos, InCirclingMode());
}

void
GlueMapWindow::DrawThermalBand(Canvas &canvas,
                               const MapHudLayout &layout) const noexcept
{
  if (!DEBUG_ALL_MAP_OVERLAYS &&
      Calculated().task_stats.total.solution_remaining.IsOk() &&
      Calculated().task_stats.total.solution_remaining.altitude_difference > 50
      && GetDisplayMode() == DisplayMode::FINAL_GLIDE)
    return;

  const PixelRect tb_rect = layout.GetThermalBandRect();

  const ThermalBandRenderer &renderer = thermal_band_renderer;

#if DEBUG_ALL_MAP_OVERLAYS
  renderer.DrawThermalBand(DebugThermalBandBasic(Basic()),
                           DebugThermalBandData(Calculated()),
                           GetComputerSettings(),
                           canvas,
                           tb_rect,
                           GetComputerSettings().task,
                           true);
  return;
#else

  if (task != nullptr) {
    ProtectedTaskManager::Lease task_manager(*task);
    renderer.DrawThermalBand(Basic(),
                             Calculated(),
                             GetComputerSettings(),
                             canvas,
                             tb_rect,
                             GetComputerSettings().task,
                             true,
                             &task_manager->GetOrderedTask().GetOrderedTaskSettings());
  } else {
    renderer.DrawThermalBand(Basic(),
                             Calculated(),
                             GetComputerSettings(),
                             canvas,
                             tb_rect,
                             GetComputerSettings().task,
                             true);
  }
#endif
}

void
GlueMapWindow::DrawStallRatio(Canvas &canvas,
                              const MapHudLayout &layout) const noexcept
{
  // JMW experimental, display stall sensor
  if (!Basic().stall_ratio_available && !DEBUG_ALL_MAP_OVERLAYS)
    return;

  const auto s = DEBUG_ALL_MAP_OVERLAYS
    ? 0.5
    : std::clamp(Basic().stall_ratio, 0., 1.);
  const PixelRect &area = layout.bottom;
  const int m = area.GetHeight() * s * s;

  const auto p = area.GetBottomRight();

  canvas.SelectBlackPen();
  canvas.DrawLine(p.At(-1, -m), p.At(-11, -m));
}
