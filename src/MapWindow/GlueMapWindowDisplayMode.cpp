// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "GlueMapWindow.hpp"
#include "UserMapScale.hpp"
#include "Terrain/RasterTerrain.hpp"
#include "Topography/Thread.hpp"
#include "Terrain/Thread.hpp"
#include "Interface.hpp"
#include "ActionInterface.hpp"
#include "Language/Language.hpp"
#include "Message.hpp"
#include "Profile/Profile.hpp"
#include "Renderer/CompassRenderer.hpp"
#include "Screen/Layout.hpp"
#include "PageActions.hpp"
#include "util/StaticString.hxx"

#ifdef ENABLE_OPENGL
#include "ui/canvas/opengl/Globals.hpp"
#endif

#include <algorithm> // for std::clamp()
#include <cmath>

void
OffsetHistory::Reset() noexcept
{
  offsets.fill(PixelPoint{0, 0});
}

inline void
OffsetHistory::Add(PixelPoint p) noexcept
{
  offsets[pos] = p;
  pos = (pos + 1) % offsets.size();
}

inline PixelPoint
OffsetHistory::GetAverage() const noexcept
{
  int x = 0;
  int y = 0;

  for (auto i = offsets.begin(), end = offsets.end(); i != end; ++i) {
    x += i->x;
    y += i->y;
  }

  PixelPoint avg;
  avg.x = x / (int) offsets.size();
  avg.y = y / (int) offsets.size();

  return avg;
}

void
GlueMapWindow::SetPan(bool enable) noexcept
{
  switch (follow_mode) {
  case FOLLOW_SELF:
    if (!enable)
      return;

    follow_mode = FOLLOW_PAN;
    break;

  case FOLLOW_PAN:
    if (enable)
      return;

    follow_mode = FOLLOW_SELF;
    break;
  }

  /* Pan keeps its own scale.  Circling zoom must not yank it; leaving
     pan restores the saved circling/cruise scale. */
  if (!enable)
    RestoreMapScale();

  FullRedraw();
}

void
GlueMapWindow::TogglePan() noexcept
{
  switch (follow_mode) {
  case FOLLOW_SELF:
    follow_mode = FOLLOW_PAN;
    break;

  case FOLLOW_PAN:
    follow_mode = FOLLOW_SELF;
    RestoreMapScale();
    break;
  }

  FullRedraw();
}

void
GlueMapWindow::PanTo(const GeoPoint &location) noexcept
{
  follow_mode = FOLLOW_PAN;
  SetLocation(location);

  FullRedraw();
}

void
GlueMapWindow::UpdateScreenBounds() noexcept
{
  MapWindow::UpdateScreenBounds();

  if (topography_thread != nullptr &&
      visible_projection.IsValid() &&
      CommonInterface::GetMapSettings().topography_enabled)
    topography_thread->Trigger(visible_projection);

  /* always service terrain even if it's not used by the map, because
     it's used by other calculations, therefore don't check if terrain
     display is enabled */
  if (terrain_thread != nullptr &&
      visible_projection.IsValid())
    terrain_thread->Trigger(visible_projection);
}

void
GlueMapWindow::PersistCurrentScale() noexcept
{
  /* Pan zoom is temporary; do not overwrite circling/cruise scales.
     A gesture spanning a climb exit must not save the climb scale
     into cruise_scale either. */
  if (IsPanning() || GestureOwnsMap())
    return;

  // The UI can announce a new phase before the map processes it.
  SavePhaseScale(last_display_mode == DisplayMode::CIRCLING);
}

void
GlueMapWindow::SavePhaseScale(bool circling) noexcept
{
  MapSettings &settings = CommonInterface::SetMapSettings();

  if (circling && settings.HasSeparateCirclingScale())
    settings.circling_scale = visible_projection.GetScale();
  else
    settings.cruise_scale = visible_projection.GetScale();

  SaveDisplayModeScales();
}

void
GlueMapWindow::SetMapScale(double scale) noexcept
{
#ifdef ENABLE_OPENGL
  CancelZoomAnimation();
#endif

  MapWindow::SetMapScale(scale);
  OnProjectionModified();
  PersistCurrentScale();
}

void
GlueMapWindow::SetFreeMapScale(double scale) noexcept
{
#ifdef ENABLE_OPENGL
  CancelZoomAnimation();
#endif

  visible_projection.SetFreeMapScale(scale);
  OnProjectionModified();
  PersistCurrentScale();
}

void
GlueMapWindow::AnimateFreeMapScale(double scale) noexcept
{
  scale = ClampUserMapScale(scale);

#ifndef ENABLE_OPENGL
  SetFreeMapScale(scale);
  QuickRedraw();
#else
  if (!visible_projection.IsValid()) {
    SetFreeMapScale(scale);
    QuickRedraw();
    return;
  }

  zoom_from_map_scale = visible_projection.GetMapScale();
  zoom_to_map_scale = scale;

  /* persist the target scale immediately */
  {
    const double saved_scale = visible_projection.GetScale();
    visible_projection.SetFreeMapScale(scale);
    PersistCurrentScale();
    visible_projection.SetScale(saved_scale);
  }

  if (zoom_from_map_scale <= 0 || zoom_to_map_scale <= 0 ||
      std::fabs(zoom_from_map_scale - scale) / zoom_from_map_scale < 0.001) {
    SetFreeMapScale(scale);
    QuickRedraw();
    return;
  }

  zoom_start_time = std::chrono::steady_clock::now();
  zoom_timer.Schedule(std::chrono::milliseconds(16));
  OnZoomTimer();
#endif
}

#ifdef ENABLE_OPENGL

void
GlueMapWindow::CancelZoomAnimation() noexcept
{
  if (!zoom_timer.IsPending())
    return;

  zoom_timer.Cancel();

  /* the target scale was already persisted; snap the visible
     projection so a mid-tween cancel does not leave an intermediate
     scale fighting the saved setting */
  if (zoom_to_map_scale > 0 && visible_projection.IsValid()) {
    visible_projection.SetFreeMapScale(zoom_to_map_scale);
    OnProjectionModified();
  }
}

void
GlueMapWindow::OnZoomTimer() noexcept
{
  constexpr auto duration = std::chrono::milliseconds(180);
  const auto elapsed = std::chrono::steady_clock::now() - zoom_start_time;
  const auto elapsed_ms =
    std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
  double t = double(elapsed_ms.count()) / double(duration.count());

  if (t >= 1) {
    visible_projection.SetFreeMapScale(zoom_to_map_scale);
    OnProjectionModified();
    QuickRedraw();
    zoom_timer.Cancel();
    return;
  }

  /* ease-out cubic; interpolate in log space so multiplicative zoom
     feels constant */
  t = 1 - (1 - t) * (1 - t) * (1 - t);
  const double from_log = std::log(zoom_from_map_scale);
  const double to_log = std::log(zoom_to_map_scale);
  const double scale = std::exp(from_log + (to_log - from_log) * t);

  visible_projection.SetFreeMapScale(scale);
  OnProjectionModified();
  QuickRedraw();
  zoom_timer.Schedule(std::chrono::milliseconds(16));
}

void
GlueMapWindow::AnimateLocation(const GeoPoint location) noexcept
{
  if (!visible_projection.IsValid() || !location.IsValid()) {
    SetLocation(location);
    QuickRedraw();
    return;
  }

  /* A cursor key takes the map away from a finger flick. */
  kinetic_timer.Cancel();

  pan_from = visible_projection.GetGeoLocation();
  pan_to = location;
  if (!pan_from.IsValid() || pan_from.DistanceS(pan_to) < 1) {
    SetLocation(location);
    QuickRedraw();
    return;
  }

  pan_start_time = std::chrono::steady_clock::now();
  pan_timer.Schedule(std::chrono::milliseconds(16));
  OnPanTimer();
}

void
GlueMapWindow::CancelPanAnimation() noexcept
{
  pan_timer.Cancel();
}

void
GlueMapWindow::OnPanTimer() noexcept
{
  constexpr auto duration = std::chrono::milliseconds(180);
  const auto elapsed = std::chrono::steady_clock::now() - pan_start_time;
  const auto elapsed_ms =
    std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
  double t = double(elapsed_ms.count()) / double(duration.count());

  if (t >= 1) {
    pan_timer.Cancel();
    MapWindow::SetLocation(pan_to);
    OnProjectionModified();
    QuickRedraw();
    return;
  }

  /* ease-out cubic, same as keyboard zoom */
  t = 1 - (1 - t) * (1 - t) * (1 - t);
  MapWindow::SetLocation(pan_from.Interpolate(pan_to, t));
  OnProjectionModified();
  QuickRedraw();
  pan_timer.Schedule(std::chrono::milliseconds(16));
}

#endif

#ifndef ENABLE_OPENGL

void
GlueMapWindow::AnimateLocation(const GeoPoint location) noexcept
{
  SetLocation(location);
  QuickRedraw();
}

#endif

GeoPoint
GlueMapWindow::GetAnimatedPanTarget() const noexcept
{
#ifdef ENABLE_OPENGL
  if (pan_timer.IsPending() && pan_to.IsValid())
    return pan_to;
#endif
  return GeoPoint::Invalid();
}

double
GlueMapWindow::GetZoomStepScale() const noexcept
{
#ifdef ENABLE_OPENGL
  if (zoom_timer.IsPending() && zoom_to_map_scale > 0)
    return zoom_to_map_scale;
#endif
  return visible_projection.GetMapScale();
}

void
GlueMapWindow::RestoreMapScale() noexcept
{
#ifdef ENABLE_OPENGL
  /* stop a pending keyboard/wheel tween so OnZoomTimer cannot overwrite
     the restored cruise/circling scale with a stale target */
  CancelZoomAnimation();
#endif

  const MapSettings &settings = CommonInterface::GetMapSettings();
  const bool circling =
    CommonInterface::GetUIState().display_mode == DisplayMode::CIRCLING;

  double scale = settings.HasSeparateCirclingScale() && circling
    ? settings.circling_scale
    : settings.cruise_scale;

#ifdef ENABLE_OPENGL
  if (OpenGL::max_map_scale > 0) {
    /* enforce the GPU-imposed zoom-out limit;
       min pixels/meter = map_resolution_factor / max_map_scale */
    const double min_scale =
      double(visible_projection.GetMinScreenDistance()) / 8.0
      / double(OpenGL::max_map_scale);
    scale = std::max(scale, min_scale);
  }
#endif

  visible_projection.SetScale(scale);
  OnProjectionModified();
}

inline void
GlueMapWindow::SaveDisplayModeScales() noexcept
{
  const MapSettings &settings = CommonInterface::GetMapSettings();

  Profile::Set(ProfileKeys::ClimbMapScale, (int)(settings.circling_scale * 10000));
  Profile::Set(ProfileKeys::CruiseMapScale, (int)(settings.cruise_scale * 10000));
}

void
GlueMapWindow::HoldClimbZoom() noexcept
{
  /* A pan zoom is thrown away on leaving pan.  It must not freeze
     circle-follow for the rest of the climb. */
  if (IsPanning())
    return;

  if (last_display_mode == DisplayMode::CIRCLING &&
      CommonInterface::GetMapSettings().HasSeparateCirclingScale())
    climb_zoom_held = true;
}

void
GlueMapWindow::SwitchZoomClimb(bool follow) noexcept
{
  const MapSettings &settings = CommonInterface::GetMapSettings();

  if (IsPanning() || !settings.HasSeparateCirclingScale())
    return;

  const bool circling =
    CommonInterface::GetUIState().display_mode == DisplayMode::CIRCLING;
  /* A hand zoom during this climb stays, including one made while a
     pinch deferred the entry.  Leaving the climb clears the hold
     first, so cruise still changes scale. */
  if (circling && climb_zoom_held)
    return;
  if (follow && !circling)
    return;

  /* Leaving a climb restores the saved cruise scale; do not
     recalculate from the polar (issue #3599). */
  if (!circling) {
    RestoreMapScale();
    return;
  }

  const auto &polar =
    CommonInterface::GetComputerSettings().polar.glide_polar_task;
  if (polar.IsValid()) {
    double speed = polar.GetVMin();
    double turn_rate = 0;
    double wind = 0;
    if (circling) {
      const MoreData &basic = CommonInterface::Basic();
      const DerivedInfo &calculated = CommonInterface::Calculated();
      /* Same 4°/s floor as the circling detector. */
      constexpr double min_rate = 4. * 0.01745329251994;
      const double heading_rate =
        calculated.turn_rate_heading_smoothed.AbsoluteRadians();
      const double track_rate =
        calculated.turn_rate_smoothed.AbsoluteRadians();
      if (basic.airspeed_available && basic.true_airspeed > 0 &&
          heading_rate >= min_rate) {
        speed = basic.true_airspeed;
        turn_rate = heading_rate;
      } else if (basic.ground_speed_available &&
                 basic.ground_speed > 0 &&
                 track_rate >= min_rate) {
        speed = basic.ground_speed;
        turn_rate = track_rate;
      }
      if (calculated.wind_available && calculated.wind.norm > 0)
        wind = calculated.wind.norm;

      /* A later sample must not replace a measured turn with the
         30 degree guess.  The entry still uses that guess. */
      if (follow && !(turn_rate > 0))
        return;
    }

    const double scale = PhaseMapScale(speed, circling, turn_rate, wind);
    if (scale > 0) {
      /* compare against the animation target, not the mid-tween
         scale, or the follow fires again on every frame of the tween */
      const double current = visible_projection.IsValid()
        ? GetZoomStepScale() : 0;
      /* Straight flight shows two minutes at minimum speed.  A climb
         shows the turn being flown and follows it when the circle
         roughly doubles or halves.  A manual zoom stays until the
         climb ends. */
      /* A follow change needs the threshold ratio and a dwell time;
         a wobble in the turn rate must not flap the map in and out. */
      if (!follow ||
          (CirclingScaleChanged(current, scale,
                                settings.circling_zoom_threshold) &&
           std::chrono::steady_clock::now() - climb_scale_change_time >=
             std::chrono::seconds(3))) {
        climb_scale_change_time = std::chrono::steady_clock::now();
        if (follow)
          /* smooth tween on OpenGL, instant on e-paper */
          AnimateFreeMapScale(scale);
        else
          /* the phase switch itself snaps; only in-climb changes
             follow the circle smoothly */
          SetFreeMapScale(scale);
      }
      return;
    }
  }

  if (!follow)
    RestoreMapScale();
}

void
GlueMapWindow::UpdateDisplayMode() noexcept
{
  /* not using MapWindowBlackboard here because these methods are
     called by the main thread */
  enum DisplayMode new_mode = CommonInterface::GetUIState().display_mode;

  const bool was_circling = last_display_mode == DisplayMode::CIRCLING;
  const bool is_circling = new_mode == DisplayMode::CIRCLING;

  if (!was_circling && is_circling)
    offset_history.Reset();

  last_display_mode = new_mode;

  if (!is_circling)
    climb_zoom_held = false;

  if (is_circling != was_circling) {
    switch_zoom_climb_pending = true;
#ifdef HAVE_MULTI_TOUCH
    if (GestureOwnsMap() && !IsPanning() &&
        CommonInterface::GetMapSettings().HasSeparateCirclingScale()) {
      if (pinch_zoom.changed)
        SavePhaseScale(was_circling);

      const auto distance = std::hypot(double(pinch_last_a.x - pinch_last_b.x),
                                       double(pinch_last_a.y - pinch_last_b.y));
      pinch_zoom.Restart(distance, visible_projection.GetMapScale());
    }
#endif
  }

  /* while panning, the user is inspecting the map; don't let a
     circling/cruise transition of the (still flying) aircraft yank
     the scale away - apply the switch once pan mode is left */
  if (switch_zoom_climb_pending && !IsPanning() && !GestureOwnsMap()) {
    switch_zoom_climb_pending = false;
    SwitchZoomClimb(false);
  } else if (is_circling && was_circling &&
             !IsPanning() && !GestureOwnsMap())
    SwitchZoomClimb(true);
}

void
GlueMapWindow::UpdateScreenAngle() noexcept
{
  /* not using MapWindowBlackboard here because these methods are
     called by the main thread */
  const NMEAInfo &basic = CommonInterface::Basic();
  const DerivedInfo &calculated = CommonInterface::Calculated();
  const MapSettings &settings = CommonInterface::GetMapSettings();
  const UIState &ui_state = CommonInterface::GetUIState();

  // force north-up if the current page is a dedicated MAP_NORTH_UP page
  const PageLayout &layout = PageActions::GetConfiguredLayout();
  if (layout.main == PageLayout::Main::MAP_NORTH_UP) {
    visible_projection.SetScreenAngle(Angle::Zero());
    OnProjectionModified();
    compass_visible = false;
    return;
  }

  /* while panning (or while a two-finger gesture owns the map), the
     screen angle is user-controlled: it stays frozen at the angle from
     pan entry, and a two-finger twist or a compass tap sets it
     directly.  Without this, the configured orientation would keep
     rotating the panned map with every fix (e.g. track-up while
     circling).  Leaving pan mode falls back to the configured
     orientation. */
  if (IsPanning() || GestureOwnsMap()) {
    compass_visible = true;
    return;
  }

  MapOrientation orientation =
    ui_state.display_mode == DisplayMode::CIRCLING
    ? settings.circling_orientation
    : settings.cruise_orientation;

  if (orientation == MapOrientation::TARGET_UP &&
      calculated.task_stats.current_leg.vector_remaining.IsValid())
    visible_projection.SetScreenAngle(calculated.task_stats.current_leg.
                                      vector_remaining.bearing);
  else if (orientation == MapOrientation::HEADING_UP)
    visible_projection.SetScreenAngle(
      basic.attitude.heading_available ? basic.attitude.heading : Angle::Zero());
  else if (orientation == MapOrientation::NORTH_UP)
    visible_projection.SetScreenAngle(Angle::Zero());
  else if (orientation == MapOrientation::WIND_UP &&
           calculated.wind_available &&
           calculated.wind.norm >= 0.5)
    visible_projection.SetScreenAngle(calculated.wind.bearing);
  else
    // normal, glider forward
    visible_projection.SetScreenAngle(
      basic.track_available ? basic.track : Angle::Zero());

  OnProjectionModified();

  /* the compass is always drawn: it doubles as a button (tap to
     cycle through the map orientations), so it must stay tappable
     with north-up, too */
  compass_visible = true;
}

/**
 * The order in which a compass tap cycles through the map
 * orientations.
 */
static constexpr MapOrientation
NextMapOrientation(MapOrientation orientation) noexcept
{
  switch (orientation) {
  case MapOrientation::TRACK_UP:
    return MapOrientation::NORTH_UP;
  case MapOrientation::NORTH_UP:
    return MapOrientation::TARGET_UP;
  case MapOrientation::TARGET_UP:
    return MapOrientation::HEADING_UP;
  case MapOrientation::HEADING_UP:
    return MapOrientation::WIND_UP;
  case MapOrientation::WIND_UP:
    return MapOrientation::TRACK_UP;
  }

  return MapOrientation::NORTH_UP;
}

[[gnu::const]]
static const char *
MapOrientationCaption(MapOrientation orientation) noexcept
{
  /* the same strings as in MapDisplayConfigPanel, so the existing
     translations are reused */
  switch (orientation) {
  case MapOrientation::TRACK_UP:
    return N_("Track up");
  case MapOrientation::NORTH_UP:
    return N_("North up");
  case MapOrientation::TARGET_UP:
    return N_("Target up");
  case MapOrientation::HEADING_UP:
    return N_("Heading up");
  case MapOrientation::WIND_UP:
    return N_("Wind up");
  }

  return "";
}

bool
GlueMapWindow::HandleCompassTap(const PixelPoint p) noexcept
{
  if (!compass_visible)
    return false;

  PixelRect rc = GetClientRect();
  rc.right -= std::min(int(top_right_margin), int(rc.GetWidth()));

  const auto pos = CompassRenderer::GetPosition(rc);
  const int radius = Layout::Scale(19);
  const PixelRect hit_box{pos.x - radius, pos.y - radius,
                          pos.x + radius + 1, pos.y + radius + 1};
  if (!hit_box.Contains(p))
    return false;

  if (IsPanning()) {
    /* while panning, tapping the compass resets a rotated map back to
       north-up; UpdateScreenAngle() leaves the angle alone while
       panning, so it is held until pan mode is left */
    visible_projection.SetScreenAngle(Angle::Zero());
    OnProjectionModified();
    QuickRedraw();
  } else
    CycleMapOrientation();

  return true;
}

inline void
GlueMapWindow::CycleMapOrientation() noexcept
{
  MapSettings &settings = CommonInterface::SetMapSettings();
  const bool circling =
    CommonInterface::GetUIState().display_mode == DisplayMode::CIRCLING;

  MapOrientation &orientation = circling
    ? settings.circling_orientation
    : settings.cruise_orientation;
  orientation = NextMapOrientation(orientation);

  StaticString<64> msg;
  msg.Format("%s: %s",
              circling ? _("Circling orientation") : _("Cruise orientation"),
              gettext(MapOrientationCaption(orientation)));
  Message::AddMessage(msg);

  ActionInterface::SendMapSettings(true);
}

void
GlueMapWindow::UpdateMapScale() noexcept
{
  /* not using MapWindowBlackboard here because these methods are
     called by the main thread */
  const DerivedInfo &calculated = CommonInterface::Calculated();
  MapSettings &settings = CommonInterface::SetMapSettings();
  const bool circling =
    CommonInterface::GetUIState().display_mode == DisplayMode::CIRCLING;

  if (circling && settings.HasSeparateCirclingScale())
    return;

  if (!IsNearSelf() || GestureOwnsMap())
    return;

  auto distance = calculated.auto_zoom_distance;
  if (settings.auto_zoom_enabled && distance > 0) {
    // Calculate distance percentage between plane symbol and map edge
    // 50: centered  100: at edge of map
    int auto_zoom_factor = circling
      ? 50
      : 100 - settings.glider_screen_position;

    // Leave 5% of full distance for target display
    auto_zoom_factor -= 5;
    // Adjust to account for map scale units
    auto_zoom_factor *= 8;

    distance /= auto_zoom_factor / 100.;

    // Clip map auto zoom range to reasonable values
    distance = std::clamp(distance, 525.,
                          settings.max_auto_zoom_distance / 10.);

    visible_projection.SetFreeMapScale(distance);
    settings.cruise_scale = visible_projection.GetScale();

    OnProjectionModified();
  }
}

void
GlueMapWindow::SetLocation(const GeoPoint location) noexcept
{
#ifdef ENABLE_OPENGL
  /* Drop a cursor-key glide so a drag or a GPS update is not
     pulled back toward the old target. */
  CancelPanAnimation();
#endif
  MapWindow::SetLocation(location);
  OnProjectionModified();
}

void
GlueMapWindow::SetLocationLazy(const GeoPoint location) noexcept
{
  if (!visible_projection.IsValid()) {
    SetLocation(location);
    return;
  }

  const auto distance_meters =
    visible_projection.GetGeoLocation().DistanceS(location);
  const auto distance_pixels =
    visible_projection.DistanceMetersToPixels(distance_meters);
  if (distance_pixels > 0.5)
    SetLocation(location);
}

void
GlueMapWindow::UpdateProjection() noexcept
{
  /* the aircraft belongs in the part of the map the user can see: the
     map may reach behind the InfoBoxes and behind the system bars and
     the display cutout, and centring it on all of that would push the
     aircraft out of sight */
  const PixelRect rc = GetHudRect(GetClientRect());

  /* not using MapWindowBlackboard here because these methods are
     called by the main thread */
  const NMEAInfo &basic = CommonInterface::Basic();
  const DerivedInfo &calculated = CommonInterface::Calculated();
  const MapSettings &settings_map = CommonInterface::GetMapSettings();
  const bool circling =
    CommonInterface::GetUIState().display_mode == DisplayMode::CIRCLING;

  const auto center = rc.GetCenter();

  const bool offset_active =
    !circling &&
    IsNearSelf() &&
    settings_map.glider_screen_position != 50 &&
    settings_map.map_shift_bias != MapShiftBias::NONE &&
    (settings_map.cruise_orientation == MapOrientation::NORTH_UP ||
     settings_map.cruise_orientation == MapOrientation::WIND_UP);

  if (!offset_active)
    offset_history.Reset();

  /* Gesture ownership is not pan UI: while still FOLLOWING the
     aircraft, freeze origin/GPS so two-finger down does not jump to
     a pan-style centred projection below the pan-entry threshold. */
  const bool freeze_for_gesture = GestureOwnsMap() && IsNearSelf();

  if (freeze_for_gesture) {
    /* keep the current screen origin */
  } else if (circling || !IsNearSelf())
    visible_projection.SetScreenOrigin(center);
  else if (offset_active) {
    PixelPoint offset{0, 0};
    double x = 0, y = 0;

    if (settings_map.map_shift_bias == MapShiftBias::TRACK) {
      if (basic.track_available &&
          basic.ground_speed_available &&
          /* 8 m/s ~ 30 km/h */
          basic.ground_speed > 8) {
        auto angle = basic.track.Reciprocal() - visible_projection.GetScreenAngle();

        const auto sc = angle.SinCos();
        x = sc.first;
        y = sc.second;
      }
    } else if (settings_map.map_shift_bias == MapShiftBias::TARGET) {
      if (calculated.task_stats.current_leg.solution_remaining.IsDefined()) {
        auto angle = calculated.task_stats.current_leg.solution_remaining
            .vector.bearing.Reciprocal() - visible_projection.GetScreenAngle();

        const auto sc = angle.SinCos();
        x = sc.first;
        y = sc.second;
      }
    }

    const double position_factor =
      (50. - settings_map.glider_screen_position) / 100.;
    offset.x = int(x * rc.GetWidth() * position_factor);
    offset.y = int(-y * rc.GetHeight() * position_factor);

    offset_history.Add(offset);
    offset = offset_history.GetAverage();

    visible_projection.SetScreenOrigin(center + offset);
  } else if (settings_map.cruise_orientation == MapOrientation::NORTH_UP ||
             settings_map.cruise_orientation == MapOrientation::WIND_UP) {
    const PixelPoint offset{0, 0};
    visible_projection.SetScreenOrigin(center + offset);
  } else
    visible_projection.SetScreenOrigin(center.x,
      ((rc.top - rc.bottom) * settings_map.glider_screen_position / 100) + rc.bottom);

  if (freeze_for_gesture || !IsNearSelf()) {
    /* no-op - the Projection's location is updated manually */
  } else if (circling && calculated.thermal_locator.estimate_valid) {
    const auto d_t = calculated.thermal_locator.estimate_location.DistanceS(basic.location);
    if (d_t <= 0) {
      SetLocationLazy(basic.location);
    } else {
      const auto d_max = 2 * visible_projection.GetMapScale();
      const auto t = std::min(d_t, d_max)/d_t;
      SetLocation(basic.location.Interpolate(calculated.thermal_locator.estimate_location,
                                            t));
    }
  } else if (basic.location_available)
    // Pan is off
    SetLocationLazy(basic.location);
  else if (!visible_projection.IsValid() && terrain != nullptr) {
    /* if there's no GPS fix yet and no home waypoint, start at the
       map center, to avoid showing a fully white map, which confuses
       users */
    if (const auto center = terrain->GetTerrainCenter();
        center.IsValid())
      SetLocation(center);
  }

  OnProjectionModified();
}
