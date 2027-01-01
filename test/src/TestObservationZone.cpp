// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Engine/Task/ObservationZones/SectorZone.hpp"
#include "Engine/Task/ObservationZones/AnnularSectorZone.hpp"
#include "Engine/Task/ObservationZones/Boundary.hpp"
#include "Geo/GeoPoint.hpp"
#include "Geo/GeoVector.hpp"
#include "Math/Angle.hpp"
#include "TestUtil.hpp"

#include <iterator>

static GeoPoint
PointAt(const GeoPoint &center, double distance, Angle bearing) noexcept
{
  return GeoVector(distance, bearing).EndPoint(center);
}

int main()
{
  plan_tests(10);

  const GeoPoint center(Angle::Zero(), Angle::Zero());
  constexpr double radius = 10000;

  /* a zero-width sector (start == end) is a full circle */
  const SectorZone full_circle(center, radius,
                               Angle::Degrees(30), Angle::Degrees(30));
  ok1(full_circle.IsInSector(PointAt(center, radius / 2, Angle::Zero())));
  ok1(full_circle.IsInSector(PointAt(center, radius / 2, Angle::Degrees(90))));
  ok1(full_circle.IsInSector(PointAt(center, radius / 2,
                                    Angle::Degrees(200))));
  ok1(full_circle.IsInSector(PointAt(center, radius / 2,
                                    Angle::Degrees(359))));

  /* a narrow sector must not be treated as a full circle */
  const SectorZone narrow(center, radius,
                          Angle::Degrees(10), Angle::Degrees(10.5));
  ok1(narrow.IsInSector(PointAt(center, radius / 2, Angle::Degrees(10.2))));
  ok1(!narrow.IsInSector(PointAt(center, radius / 2, Angle::Degrees(200))));
  ok1(!narrow.IsInSector(PointAt(center, radius / 2, Angle::Zero())));

  /* the boundary of a narrow sector is a thin wedge, not a ~360 deg arc */
  const auto narrow_size = std::distance(narrow.GetBoundary().begin(),
                                          narrow.GetBoundary().end());
  const auto full_size = std::distance(full_circle.GetBoundary().begin(),
                                       full_circle.GetBoundary().end());
  ok1(narrow_size < 6);
  ok1(full_size > 20);

  /* annular sector with a narrow angle: same containment semantics */
  const AnnularSectorZone annular(center, radius,
                                  Angle::Degrees(10), Angle::Degrees(10.5),
                                  1000);
  ok1(!annular.IsInSector(PointAt(center, radius / 2, Angle::Degrees(200))));

  return exit_status();
}
