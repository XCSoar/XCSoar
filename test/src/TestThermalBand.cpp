// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TestUtil.hpp"
#include <stdio.h>
#include <algorithm>

#include "Engine/ThermalBand/ThermalEncounterBand.hpp"
#include "Engine/ThermalBand/ThermalEncounterCollection.hpp"

using namespace std::chrono;

static int verbose = 1;

static void report(ThermalBand& band, const char* title)
{
  if (!verbose)
    return;

  printf("# band %s\n", title);
  const unsigned s = band.size();
  for (unsigned i=0; i<s; ++i) {
    const ThermalSlice& s = band.GetSlice(i);
    printf("# %g %g %g %g %g %g\n",
           band.GetSliceCenter(i), s.w_n, s.n, s.w_t, s.dt.count(), s.time.count());
  }
}

/* the drawn profile must not fold back or rise above the height
   reached */
static bool
centers_ascending(const ThermalBand &band)
{
  for (unsigned i = 1; i < band.size(); ++i)
    if (band.GetSliceCenter(i) < band.GetSliceCenter(i - 1))
      return false;
  return true;
}

static void
simulate_climb(ThermalEncounterBand& band,
               TimeStamp &t, double &h,
               const FloatDuration td,
               const FloatDuration dt,
               const double w0,
               const double w1)
{
  const TimeStamp ts = t;
  const TimeStamp te = ts+td;
  for (; t< te; t+= dt) {
    double f = (t-ts)/td;
    h += (w0*(1-f)+w1*(f))*dt.count();
    band.AddSample(t, h);
  }
}

static void
thermal_encounter_test(const FloatDuration telapsed,
                       const FloatDuration dt,
                       const double w0,
                       const double w1)
{
  ThermalEncounterBand band;
  TimeStamp t{};
  double h=123;
  const double w_tol = 0.1*(w0+w1)/2;

  band.Reset();

  simulate_climb(band, t, h, telapsed, dt, w0, w1);

  ok1(band.Valid());
  ok1(abs(band.GetTimeElapsed()-telapsed)< dt);
  if (verbose) printf("# Time elapsed %g %g\n", band.GetTimeElapsed().count(), telapsed.count());

  const unsigned s = band.size();
  ok1(fabs(band.GetSliceCenter(s-1)-h) < 0.01);
  ok1(centers_ascending(band));
  if (verbose) printf("# Ceiling %g %g\n", band.GetSliceCenter(s-1), h);

  ok1(fabs(band.GetSlice(0).w_n-w0) < w_tol);
  ok1(fabs(band.GetSlice(0).w_t-w0) < w_tol);

  ok1(fabs(band.GetSlice(s-1).w_n-w1) < w_tol);
  ok1(fabs(band.GetSlice(s-1).w_t-w1) < w_tol);

  report(band,"enc");
}

static void
thermal_collection_test(const FloatDuration telapsed,
                        const FloatDuration dt,
                        const double w0,
                        const double w1)
{
  ThermalEncounterCollection col;

  ThermalEncounterBand band;

  band.Reset();

  const double h0 = 123;
  const double n_tol = 0.001;
  const double w_tol = 0.1*(w0+w1)/2;
  TimeStamp t{};
  double h= h0;
  double h_max = h0;

  printf("# 1------\n");
  col.Reset();

  simulate_climb(band, t, h, telapsed, dt, w0, w0);
  h_max = std::max(h_max, h);
  report(band,"enc");
  col.Merge(band);
  ok1(col.Valid());
  report(col,"col");

  printf("# 2------\n");
  // same climb, later
  band.Reset();
  t += seconds{100}; h = h0;
  simulate_climb(band, t, h, telapsed, dt, w0, w0);
  h_max = std::max(h_max, h);
  report(band,"enc");
  col.Merge(band);
  report(col,"col");

  // expect two climbs at base and ceiling
  ok1(fabs(col.GetSlice(0).n-2)< n_tol);
  ok1(fabs(col.GetSlice(col.size()-2).n-2)< n_tol);

  printf("# 3------\n");
  // different climb, half way up
  band.Reset();
  t += seconds{100}; h = h0+45;
  simulate_climb(band, t, h, seconds{35}, dt, w1, w1);
  h_max = std::max(h_max, h);
  report(band,"enc");
  col.Merge(band);
  report(col,"col");

  // expect two climbs at base and ceiling, 3 in middle
  ok1(fabs(col.GetSlice(0).n-2)< n_tol);
  ok1(fabs(col.GetSlice(col.size()-2).n-2)< n_tol);
  ok1(fabs(col.GetSlice(col.size()/2).n-3)< n_tol);

  const double we = (w0*2+w1)/3;

  // expect strengths of climbs at ends w0, and middle we
  ok1(fabs(col.GetSlice(0).w_n-w0) < w_tol);
  ok1(fabs(col.GetSlice(col.size()-2).w_n-w0) < w_tol);
  ok1(fabs(col.GetSlice(col.size()/2).w_n-we) < w_tol);

  ok1(centers_ascending(col));
  ok1(col.GetSliceCenter(col.size() - 1) <= h_max);
}


int main() 
{
  const int num_encounter_tests = 8;
  const int num_collection_tests = 2;
  plan_tests(8*num_encounter_tests + 11*num_collection_tests);

  // test different thermal strengths
  thermal_encounter_test(FloatDuration{100},FloatDuration{1},1,1);
  thermal_encounter_test(FloatDuration{100},FloatDuration{1},10,10);
  thermal_encounter_test(FloatDuration{100},FloatDuration{1},0.1,0.1);

  // test forcing decimation
  thermal_encounter_test(FloatDuration{1000},FloatDuration{1},1,1);

  // test thermal increasing strength, for different durations
  thermal_encounter_test(FloatDuration{100},FloatDuration{1},1,3);
  thermal_encounter_test(FloatDuration{300},FloatDuration{1},1,3);

  // test thermal decreasing strength
  thermal_encounter_test(FloatDuration{300},FloatDuration{1},3,1);

  // test thermal decreasing strength
  thermal_encounter_test(FloatDuration{300},FloatDuration{1},3,1);

  // test collection, same strength
  thermal_collection_test(FloatDuration{100},FloatDuration{1},1,1);

  // test collection, different strength
  thermal_collection_test(FloatDuration{100},FloatDuration{1},1,0.5);

  return exit_status();
}
