// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TaskAutoPilot.hpp"
#include "TaskAccessor.hpp"
#include "Task/Stats/ElementStat.hpp"
#include "GlideSolvers/GlidePolar.hpp"
#include "Plane/Plane.hpp"

#include <algorithm> // for std::clamp()

#include <stdlib.h>

void
AutopilotParameters::SetIdeal()
{
  bearing_noise = 0;
  turn_speed = 90.0;
}

void
AutopilotParameters::SetRealistic()
{
  bearing_noise = 20;
  turn_speed = 12;
}

TaskAutoPilot::TaskAutoPilot(const AutopilotParameters &_parms)
  :parms(_parms), heading_filter(8), heading_noise_state(1),
   climb_rate(2.0), speed_factor(1.0) {}

void
TaskAutoPilot::Start(const TaskAccessor& task)
{
  // construct list of places we will fly to.
  // we dont do this dynamically so it is remembered even if
  // the task is advanced/retreated.

  if (task.IsOrdered()) {
    // construct list

    // this pilot is inaccurate, he flies to a random point in the OZ,
    // and starts in the start OZ.

    w[1] = task.GetRandomOZPoint(0, parms.target_noise);
    w[0] = task.GetRandomOZPoint(1, parms.target_noise);

  } else {
    // for non-ordered tasks, start at the default location

    w[1] = location_start;
    if (task.IsEmpty())
      // go somewhere nearby
      w[0] = location_previous;
    else
      // go directly to the target
      w[0] = task.GetRandomOZPoint(0, parms.target_noise);
  }

  // pick up the locations from the task to be used to initialise
  // the aircraft simulator

  location_start = GetStartLocation(task);
  location_previous = GetStartLocation(task, false);

  awp = 0;

  // reset the heading
  heading = Angle::Zero();
  heading_filter.Reset(0);
  heading_noise_state = 1;

  acstate = Cruise;
}

GeoPoint
TaskAutoPilot::GetStartLocation(const TaskAccessor& task, bool previous)
{
  if (!previous && (task.IsOrdered())) {
    // set start location to 200 meters directly behind start
    // (otherwise start may fail to trigger)
    Angle brg = w[0].Bearing(w[1]);
    return GeoVector(200, brg).EndPoint(w[1]);
  }

  return w[0];
}

bool
TaskAutoPilot::HasTarget([[maybe_unused]] const TaskAccessor& task) const
{
  return parms.goto_target && awp > 0;
}

GeoPoint
TaskAutoPilot::GetTarget(const TaskAccessor& task) const
{
  if (HasTarget(task)) {
    // in this mode, we go directly to the target
    const auto p = task.GetActiveTaskPointLocation();
    if (p.IsValid())
      return p;
  }

  // head towards the rough location
  return w[0];
}


Angle
TaskAutoPilot::GetHeadingDeviation()
{
  auto noise_mag = acstate == Climb
    ? parms.bearing_noise / 2.
    : parms.bearing_noise;

  // Sector aim points use rand(). A shared sequence made a noisy
  // flight aim at different points than the ideal one.
  heading_noise_state = heading_noise_state * 1103515245u + 12345u;
  const double unit = ((heading_noise_state >> 16) & 0x7fffu) / 32768.;
  const double r = unit * 2. - 1.;
  auto deviation = heading_filter.Update(noise_mag * r);
  return Angle::Degrees(deviation).AsDelta();
}

double
TaskAutoPilot::GetTargetHeight(const TaskAccessor& task) const
{
  return task.GetTargetHeight();
}

void
TaskAutoPilot::UpdateMode(const TaskAccessor& task, const AircraftState& state)
{
  const auto above_final_glide = task.GetRemainingAltitudeDifference();

  switch (acstate) {
  case Cruise:
    /* XXX this condition is probably broken */
    if (awp > 0 && above_final_glide && *above_final_glide >= 0) {
      acstate = FinalGlide;
      OnModeChange();
    } else if (state.altitude <= GetTargetHeight(task)) {
      acstate = Climb;
      OnModeChange();
    }
    break;
  case FinalGlide:
    if (above_final_glide && *above_final_glide < -20) {
      acstate = Climb;
      OnModeChange();
    }
    break;
  case Climb:
    /* XXX this condition is probably broken */
    if (awp > 0 && above_final_glide && *above_final_glide >= 0) {
      acstate = FinalGlide;
      OnModeChange();
    } else if (state.altitude >= 1500) {
      acstate = Cruise;
      OnModeChange();
    }
    break;
  };
}

void
TaskAutoPilot::UpdateCruiseBearing(const TaskAccessor& task,
                                   const AircraftState& state,
                                   const FloatDuration timestep) noexcept
{
  const ElementStat &stat = task.GetLegStats();
  Angle bct = stat.solution_remaining.cruise_track_bearing;
  Angle bearing;

  if (HasTarget(task)) {
    bearing = stat.solution_remaining.vector.bearing;

    if (parms.enable_bestcruisetrack &&
        stat.solution_remaining.vector.distance > 1000)
      bearing = bct;

  } else {
    bearing = state.location.Bearing(GetTarget(task));
  }

  if (state.wind.norm > 0 && state.true_airspeed > 0) {
    const auto sintheta = (state.wind.bearing - bearing).sin();
    if (fabs(sintheta) > 0.0001)
      bearing +=
        Angle::asin(sintheta * state.wind.norm / state.true_airspeed);
  }

  auto diff = (bearing - heading).AsDelta();
  auto d = diff.Degrees();
  auto max_turn = parms.turn_speed * timestep.count();
  heading += Angle::Degrees(std::clamp(d, -max_turn, max_turn));
  if (parms.bearing_noise > 0)
    heading += GetHeadingDeviation() * timestep.count();

  heading = heading.AsBearing();
}

/**
 * The demo flies a glider even when none is set up.
 */
static GlidePolar
MakeDemoPolar() noexcept
{
  GlidePolar polar(0);
  polar.SetCoefficients(PolarCoefficients(0.00157, -0.0734, 1.48), false);
  polar.SetReferenceMass(300, false);
  polar.SetEmptyMass(300, false);
  polar.SetCrewMass(90, false);
  polar.SetMaxCruiseSpeed(DEFAULT_MAX_CRUISE_SPEED, false);
  polar.Update();
  polar.SetMC(0);
  return polar;
}

void
TaskAutoPilot::UpdateState(const TaskAccessor& task, AircraftState& state,
                           const FloatDuration timestep) noexcept
{
  static const GlidePolar demo_polar = MakeDemoPolar();
  const GlidePolar &glide_polar = task.GetGlidePolar().IsValid()
    ? task.GetGlidePolar()
    : demo_polar;

  switch (acstate) {
  case Cruise:
  case FinalGlide:
  {
    const ElementStat &stat = task.GetLegStats();
    if (stat.solution_remaining.IsDefined() &&
        stat.solution_remaining.v_opt > 0)
      state.true_airspeed = stat.solution_remaining.v_opt * speed_factor;
    else
      state.true_airspeed = glide_polar.GetMacCreadySpeed();

    state.vario = -glide_polar.SinkRate(state.true_airspeed) * parms.sink_factor;
    UpdateCruiseBearing(task, state, timestep);
    break;
  }
  case Climb: {
    state.true_airspeed = glide_polar.GetMinSinkSpeed();
    auto d = parms.turn_speed * timestep.count();
    if (d < 360)
      heading += Angle::Degrees(d);

    if (parms.bearing_noise > 0)
      heading += GetHeadingDeviation() * timestep.count();

    heading = heading.AsBearing();
    state.vario = climb_rate * parms.climb_factor;
    break;
  }
  }

  state.netto_vario = state.vario + glide_polar.SinkRate(state.true_airspeed);
}

bool
TaskAutoPilot::IsFarFromTarget(const TaskAccessor& task,
                               const AircraftState& state)
{
  // are we considered close to the target?

  if (task.IsEmpty() || !task.GetLegStats().remaining.IsDefined())
    return w[0].DistanceS(state.location) > state.ground_speed;

  bool d_far = task.GetLegStats().remaining.GetDistance() > 100;

  if (!task.IsOrdered())
    // cheat for non-ordered tasks
    return d_far;

  bool entered = awp >= task.size() || task.HasEntered(awp);

  if (HasTarget(task))
    return d_far || !entered;

  auto dc = w[0].DistanceS(state.location);
  if (awp == 0)
    return (dc > state.ground_speed);

  return dc > state.ground_speed || !entered;
}

bool
TaskAutoPilot::DoAdvance(TaskAccessor& task)
{
  if (task.IsOrdered() && awp == 0)
    awp++;

  awp++;

  if (HasFinished(task))
    return false;

  task.SetActiveTaskPoint(awp);
  GetAWP(task);

  return true;
}

bool
TaskAutoPilot::HasFinished(const TaskAccessor &task) const
{
  if (task.IsFinished())
    return true;

  if (task.IsOrdered())
    return awp >= task.size();
  else
    return awp >= 1;
}

void
TaskAutoPilot::AdvanceIfRequired(TaskAccessor& task)
{
  bool manual_start = false;

  if (task.IsStarted() && (task.GetActiveTaskPointIndex() == 0)) {
    manual_start = true;
    awp++;
  }

  if (HasTarget(task) || manual_start) {
    if (task.GetActiveTaskPointIndex() < awp) {
      // manual advance
      task.SetActiveTaskPoint(awp);
      OnManualAdvance();
      GetAWP(task);
    }
  }

  if (task.GetActiveTaskPointIndex() > awp) {
    awp = task.GetActiveTaskPointIndex();
    GetAWP(task);
  }
}

void
TaskAutoPilot::GetAWP(const TaskAccessor &task)
{
  w[0] = task.GetRandomOZPoint(awp, parms.target_noise);
}

bool
TaskAutoPilot::UpdateComputer(TaskAccessor& task, const AircraftState& state)
{
  if (!IsFarFromTarget(task, state)) {
    OnClose();
    return DoAdvance(task);
  }

  AdvanceIfRequired(task);

  return !HasFinished(task);
}

bool
TaskAutoPilot::UpdateAutopilot(TaskAccessor &task, const AircraftState &state)
{
  UpdateMode(task, state);
  return UpdateComputer(task, state);
}

