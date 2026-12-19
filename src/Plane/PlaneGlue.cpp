// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "PlaneGlue.hpp"
#include "PlaneFileGlue.hpp"
#include "Plane.hpp"
#include "Profile/Map.hpp"
#include "Computer/Settings.hpp"
#include "system/Path.hpp"

#include <algorithm> // for std::clamp()

void
PlaneGlue::FromProfile(Plane &plane, const ProfileMap &profile) noexcept
{
  auto plane_path = profile.GetPath("PlanePath");
  if (plane_path != nullptr && PlaneGlue::ReadFile(plane, plane_path))
    return;

  /* No plane profile file loaded - default plane is active.
     Set safe defaults matching PlaneFileGlue::Read() for missing
     fields, so that contest scoring and other consumers get sane
     values even without a plane file. */
  plane = Plane{};
  plane.handicap = 100;
  plane.max_speed = 55.555;
}

bool
PlaneGlue::Synchronize(const Plane &plane, ComputerSettings &settings,
                       GlidePolar &gp) noexcept
{
  settings.contest.handicap = plane.handicap;
  settings.plane.competition_id = plane.competition_id;
  settings.plane.registration = plane.registration;
  settings.plane.type = plane.type;
  settings.plane.weglide_glider_type = plane.weglide_glider_type;

  /* Don't apply polar if no plane profile is loaded (reference_mass == 0)
   * - wait for device POLAR data instead */
  if (plane.polar_shape.reference_mass <= 0)
    return true;

  PolarCoefficients pc = plane.polar_shape.CalculateCoefficients();
  if (!pc.IsValid()) {
    gp.SetInvalid();
    return false;
  }

  gp.SetCoefficients(pc, false);

  gp.SetReferenceMass(plane.polar_shape.reference_mass, false);
  gp.SetEmptyMass(plane.empty_mass, false);

  /* without any dry mass, e.g. an empty mass of 0 and no crew, there
     is no plane to fly; ballast left from the previous plane must not
     make up for it */
  if (gp.GetDryMass() <= 0) {
    gp.SetInvalid();
    return false;
  }

  // Ballast weight - set max_ballast directly (configured value)
  gp.SetMaxBallast(plane.max_ballast, false);

  gp.SetWingArea(plane.wing_area);

  gp.SetVMax(DEFAULT_MAX_SPEED, false);

  gp.Update();

  if (plane.max_speed > 0 && gp.IsValid())
    gp.SetVMax(std::clamp(plane.max_speed,
                          gp.GetVMin() + 10, DEFAULT_MAX_SPEED));

  return gp.IsValid();
}
