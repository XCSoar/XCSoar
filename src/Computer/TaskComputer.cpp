// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TaskComputer.hpp"
#include "Atmosphere/AirDensity.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "Engine/Task/TaskManager.hpp"
#include "Engine/Task/Ordered/OrderedTask.hpp"
#include "Engine/Waypoint/Waypoints.hpp"
#include "NMEA/Aircraft.hpp"
#include "NMEA/MoreData.hpp"
#include "NMEA/Derived.hpp"
#include "Settings.hpp"

#include <algorithm>

using std::max;
using namespace std::chrono;

// JMW TODO: abstract up to higher layer so a base copy of this won't
// call any event

TaskComputer::TaskComputer(ProtectedTaskManager &_task,
                           const Airspaces &airspace_database,
                           const ProtectedAirspaceWarningManager *warnings)
  :task(_task),
   route(airspace_database, warnings),
   contest(trace.GetFull(), trace.GetContest(), trace.GetSprint())
{
  task.SetRoutePlanner(&route.GetProtectedRoutePlanner());
}

void
TaskComputer::ResetFlight([[maybe_unused]] const bool full)
{
  task.Reset();
  route.ResetFlight();
  trace.Reset();
  contest.Reset();

  valid_last_state = false;
  last_flying = false;

  last_location_available.Clear();
}

void
TaskComputer::ProcessBasicTask(const MoreData &basic,
                               DerivedInfo &calculated,
                               const ComputerSettings &settings_computer,
                               bool force)
{
  trace.Update(settings_computer, basic, calculated);

  ProtectedTaskManager::ExclusiveLease _task(task);

  _task->SetTaskBehaviour(settings_computer.task);

  if (settings_computer.polar.glide_polar_task.IsValid())
    if (const auto altitude = basic.GetAnyAltitude())
      _task->SetDensityRatio(AirDensityRatio(*altitude));

  const AircraftState current_as = ToAircraftState(basic, calculated);

  if (force || (last_location_available &&
                basic.location_available.Modified(last_location_available))) {
    const AircraftState &last_as = valid_last_state ? last_state : current_as;

    _task->Update(current_as, last_as);

    last_state = current_as;
    valid_last_state = true;

    const auto fallback_mc = calculated.last_thermal.IsDefined() &&
      calculated.last_thermal_average_smooth > 0
      ? calculated.last_thermal_average_smooth
      : 0;
    if (_task->UpdateAutoMC(current_as, fallback_mc))
      calculated.ProvideAutoMacCready(basic.clock,
                                      _task->GetGlidePolar().GetMC());
  } else {
    _task->UpdateCommonStatsPolar(current_as);
  }

  last_location_available = basic.location_available;

  calculated.task_stats = _task->GetStats();
  calculated.ordered_task_stats = _task->GetOrderedTask().GetStats();
  calculated.common_stats = _task->GetCommonStats();
  calculated.glide_polar_safety = _task->GetSafetyPolar();
}

void
TaskComputer::ProcessMoreTask(const MoreData &basic,
                              DerivedInfo &calculated,
                              const ComputerSettings &settings_computer)
{
  const GlidePolar &glide_polar = settings_computer.polar.glide_polar_task;
  const GlidePolar &safety_polar = calculated.glide_polar_safety;

  route.ProcessRoute(basic, calculated,
                     settings_computer.task.glide,
                     settings_computer.task.route_planner,
                     glide_polar, safety_polar);

  if (glide_polar.IsValid()) {
    calculated.V_stf = settings_computer.features.block_stf_enabled
      ? calculated.common_stats.V_block
      : calculated.common_stats.V_dolphin;
    calculated.V_stf_available = calculated.V_stf > 0;
  } else {
    calculated.V_stf = 0;
    calculated.V_stf_available = false;
  }

  if (calculated.task_stats.current_leg.vector_remaining.IsValid()) {
    const GeoVector &v = calculated.task_stats.current_leg.vector_remaining;
    calculated.auto_zoom_distance = v.distance;
  }
}

[[gnu::pure]]
static TracePoint
Predicted(const ContestSettings &settings,
          const MoreData &basic,
          const ElementStat &current_leg)
{
  if (!basic.time_available || !basic.gps_altitude_available ||
      !settings.predict ||
      !current_leg.location_remaining.IsValid() ||
      !current_leg.solution_remaining.IsDefined())
    return TracePoint::Invalid();

  /* predict that the next task point will be reached, using the
     calculated remaining time and the minimum arrival altitude */
  return TracePoint(current_leg.location_remaining,
                    (basic.time + current_leg.time_remaining_now).Cast<duration<unsigned>>(),
                    current_leg.solution_remaining.min_arrival_altitude,
                    0, 0);
}

void
TaskComputer::ProcessIdle(const MoreData &basic, DerivedInfo &calculated,
                          const ComputerSettings &settings_computer,
                          bool exhaustive)
{
  const TracePoint predicted =
    Predicted(settings_computer.contest, basic,
              calculated.task_stats.current_leg);

  if (exhaustive)
    contest.SolveExhaustive(settings_computer.contest, predicted,
                            calculated.contest_stats);
  else
    contest.Solve(settings_computer.contest, predicted,
                  calculated.contest_stats);

  const AircraftState as = ToAircraftState(basic, calculated);

  ProtectedTaskManager::ExclusiveLease _task(task);
  _task->UpdateIdle(as);
}

void 
TaskComputer::ProcessAutoTask([[maybe_unused]] const NMEAInfo &basic,
                              const DerivedInfo &calculated,
                              Waypoints &waypoints)
{
  if (!calculated.flight.flying) {
    /* not flying (yet) */
    last_flying = false;
    return;
  }

  if (last_flying)
    /* still flying, not a takeoff */
    return;

  last_flying = true;

  if (calculated.altitude_agl_valid && calculated.altitude_agl > 500)
    return;

  // Use terrain altitude if available, otherwise fall back to GPS/baro altitude
  // from takeoff detection (better than 0 when terrain data is unavailable)
  const double elevation = calculated.terrain_valid
    ? calculated.terrain_altitude
    : calculated.flight.takeoff_altitude;

  ProtectedTaskManager::ExclusiveLease _task(task);
  _task->TakeoffAutotask(calculated.flight.takeoff_location, elevation,
                         waypoints);
}

void 
TaskComputer::SetTerrain(const RasterTerrain* _terrain)
{
  route.set_terrain(_terrain);
}
