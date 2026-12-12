// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/* the metadata a contest solution carries besides its locations:
   altitudes, predicted points and the triangle flag */

#include "Engine/Contest/ContestManager.hpp"
#include "Engine/Trace/Trace.hpp"
#include "Geo/GeoVector.hpp"
#include "TestUtil.hpp"

using namespace std::chrono;

static constexpr unsigned POINTS_PER_SIDE = 30;
static constexpr unsigned STEP = 30; // seconds between fixes

/* the altitude of the fix at time t, unique per fix */
static constexpr int
AltitudeAt(unsigned t) noexcept
{
  return 1000 + int(t / STEP);
}

/* a closed, nearly equilateral triangle of about 30 km sides, flown
   at a steady climb */
static void
FlyTriangle(Trace &trace) noexcept
{
  const GeoPoint a(Angle::Degrees(7), Angle::Degrees(51));
  const GeoPoint b = GeoVector(30000, Angle::Degrees(90)).EndPoint(a);
  const GeoPoint c = GeoVector(30000, Angle::Degrees(30)).EndPoint(a);
  const GeoPoint corners[] = {a, b, c, a};

  unsigned t = 0;
  for (unsigned side = 0; side < 3; ++side) {
    for (unsigned i = 0; i < POINTS_PER_SIDE; ++i, t += STEP) {
      const GeoPoint p = corners[side]
        .Interpolate(corners[side + 1], double(i) / POINTS_PER_SIDE);
      trace.push_back(TracePoint(p, duration<unsigned>(t),
                                 AltitudeAt(t), 0, 0));
    }
  }

  trace.push_back(TracePoint(a, duration<unsigned>(t),
                             AltitudeAt(t), 0, 0));
}

/* the first n points are recorded fixes with that fix's altitude */
static bool
IsRecorded(const ContestTraceVector &solution, unsigned n) noexcept
{
  for (unsigned i = 0; i < n; ++i) {
    const auto &p = solution[i];
    const unsigned t = duration_cast<seconds>(p.GetTime()).count();
    if (p.predicted || p.GetAltitude() != AltitudeAt(t))
      return false;
  }

  return true;
}

static void
TestRecorded() noexcept
{
  Trace trace;
  FlyTriangle(trace);

  ContestManager manager(Contest::OLC_PLUS, trace, trace, trace);
  manager.SolveExhaustive();
  const ContestStatistics &stats = manager.GetStats();

  /* 0 is the classic path, 1 the FAI triangle */
  ok1(stats.GetResult(0).IsDefined());
  ok1(!stats.GetResult(0).triangle);
  ok1(IsRecorded(stats.GetSolution(0), stats.GetSolution(0).size()));

  ok1(stats.GetResult(1).IsDefined());
  ok1(stats.GetResult(1).triangle);
  ok1(IsRecorded(stats.GetSolution(1), stats.GetSolution(1).size()));
}

static void
TestPredicted() noexcept
{
  Trace trace;
  FlyTriangle(trace);

  /* well beyond the far corner, so that the classic path ends
     there */
  const TracePoint &last = trace.back();
  const GeoPoint far =
    GeoVector(100000, Angle::Degrees(90)).EndPoint(last.GetLocation());
  const unsigned arrival = 2 * 3 * POINTS_PER_SIDE * STEP;
  static constexpr int PREDICTED_ALTITUDE = 500;

  ContestManager manager(Contest::OLC_CLASSIC, trace, trace, trace);
  manager.SetPredicted(TracePoint(far, duration<unsigned>(arrival),
                                  PREDICTED_ALTITUDE, 0, 0));
  manager.SolveExhaustive();
  const ContestStatistics &stats = manager.GetStats();
  const ContestTraceVector &solution = stats.GetSolution(0);

  ok1(stats.GetResult(0).IsDefined());
  ok1(!stats.GetResult(0).triangle);
  ok1(!solution.empty() && solution.back().predicted);
  ok1(!solution.empty() &&
      solution.back().GetAltitude() == PREDICTED_ALTITUDE);

  ok1(!solution.empty() && IsRecorded(solution, solution.size() - 1));
}

int
main() noexcept
{
  plan_tests(11);

  TestRecorded();
  TestPredicted();

  return exit_status();
}
