// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "GlidePolar.hpp"
#include "GlideState.hpp"
#include "GlideResult.hpp"
#include "Math/ZeroFinder.hpp"
#include "Math/Quadratic.hpp"
#include "Math/Util.hpp"
#include "Navigation/Aircraft.hpp"

#include <algorithm>
#include <cmath>

#include <cassert>

void
GlidePolar::Update() noexcept
{
  assert(bugs > 0);

  if (!reference_polar.IsValid()) {
    min_sink_speed = max_cruise_speed = 0;
    return;
  }

  if (reference_mass <= 0 || GetTotalMass() <= 0) {
    min_sink_speed = max_cruise_speed = 0;
    return;
  }

  const auto loading_factor = sqrt(GetTotalMass() / reference_mass);
  const auto inv_bugs = 1. / bugs;

  polar.a = inv_bugs * reference_polar.a / loading_factor;
  polar.b = inv_bugs * reference_polar.b;
  polar.c = inv_bugs * reference_polar.c * loading_factor;

  assert(polar.IsValid());

  UpdateSinkRateAtMaxCruise();
  UpdateMinSink();
}

void
GlidePolar::UpdateSinkRateAtMaxCruise() noexcept
{
  assert(polar.IsValid());

  sink_rate_at_max_cruise = SinkRate(max_cruise_speed);
}

void
GlidePolar::SetBugs(double clean) noexcept
{
  assert(clean > 0 && clean <= 1);
  bugs = clean;
  Update();
}

void
GlidePolar::SetBallastLitres(double litres) noexcept
{
  assert(litres >= 0);
  ballast_litres = litres;
  Update();
}

void
GlidePolar::SetBallastFraction(double fraction) noexcept
{
  assert(fraction >= 0 && fraction <= 1);
  ballast_litres = fraction * max_ballast;
  Update();
}

void
GlidePolar::SetBallastOverload(double overload) noexcept
{
  assert(overload > 0);
  const double total_mass = overload * GetReferenceMass();
  ballast_litres = total_mass - GetDryMass();
  if (ballast_litres < 0)
    ballast_litres = 0;
  Update();
}

double
GlidePolar::GetBallastFraction() const noexcept
{
  if (max_ballast <= 0)
    return 0;
  return std::min(GetBallastLitres() / max_ballast, 1.0);
}

double
GlidePolar::GetBallastOverload() const noexcept
{
  const auto ref = GetReferenceMass();
  if (ref <= 0)
    return 1.0;
  return GetTotalMass() / ref;
}

void
GlidePolar::SetMC(const double _mc) noexcept
{
  mc = _mc;

  if (mc > 0)
    inv_mc = 1. / mc;
  else
    inv_mc = 0;

  if (IsValid())
    UpdateMacCreadySpeed();
}

void
GlidePolar::SetMCLimitedByCruise(const bool limited) noexcept
{
  if (limit_mc_to_cruise == limited)
    return;

  limit_mc_to_cruise = limited;

  if (IsValid())
    UpdateMacCreadySpeed();
}

void
GlidePolar::SetDensityRatio(const double dr) noexcept
{
  const double safe_dr = (dr > 0.0 && std::isfinite(dr)) ? dr : 1.0;
  if (safe_dr == density_ratio)
    return;

  density_ratio = safe_dr;
  Update();
}

double
GlidePolar::MSinkRate(const double V) const noexcept
{
  return SinkRate(V) + mc;
}

double
GlidePolar::SinkRate(const double V) const noexcept
{
  assert(polar.IsValid());

  const double v_ias = V / density_ratio;
  return density_ratio * (v_ias * (v_ias * polar.a + polar.b) + polar.c);
}

double
GlidePolar::SinkRate(const double V, const double n) const noexcept
{
  const auto w0 = SinkRate(V);
  const auto vl = mc_speed / std::max(mc_speed / 2, V);
  return std::max(0.,
                  w0 + (0.5 * V / mc_glide_ratio) * (n * n - 1) * vl * vl);
}

#if 0
/**
 * Finds VOpt for a given MacCready setting
 * Intended to be used temporarily.
 */
class GlidePolarVopt: public ZeroFinder
{
  const GlidePolar &polar;

public:
  /**
   * Constructor.
   *
   * @param _polar Glide polar to optimise
   * @param vmin Minimum speed to search (m/s)
   * @param vmax Maximum speed to search (m/s)
   *
   * @return Initialised object (no search yet)
   */
  GlidePolarVopt(const GlidePolar &_polar, const double vmin, const double vmax) noexcept
    :ZeroFinder(vmin, vmax, TOLERANCE_BEST_LD),
     polar(_polar)
  {
  }

  /**
   * Glide ratio function
   *
   * @param V Speed (m/s)
   *
   * @return MacCready-adjusted inverse glide ratio
   */
  double f(const double V) noexcept override {
    return -V/polar.MSinkRate(V);
  }
};
#endif

void
GlidePolar::UpdateMacCreadySpeed() noexcept
{
#if 0
  // this method to be used if polar is not parabolic
  GlidePolarVopt gpvopt(*this, min_sink_speed, max_cruise_speed);
  mc_speed = gpvopt.find_min(mc_speed);
#else
  assert(polar.IsValid());
  assert(mc >= 0);

  /* density-scaled polar: w'(v) = (a/DR) v^2 + b v + c DR; the
     MacCready setting is a true vertical speed and must not be
     scaled, so the optimum is sqrt((c DR + mc) DR / a) -- consistent
     with GlidePolarSpeedToFly and GetBestGlideRatioSpeed() */
  const double vbld = sqrt((polar.c * density_ratio + mc) *
                           density_ratio / polar.a);
  /* Speed-to-fly stops at maximum cruise. Reach on the safety polar
     does not, so a Safety MC whose speed lies past that cap still
     steepens the glide. */
  mc_speed = std::max(vbld, min_sink_speed);
  if (limit_mc_to_cruise)
    mc_speed = std::min(mc_speed, max_cruise_speed);
  mc_sink_rate = SinkRate(mc_speed);
  mc_glide_ratio = mc_speed / mc_sink_rate;
#endif
}

#if 0
/**
 * Finds min sink speed.
 * Intended to be used temporarily.
 */
class GlidePolarMinSink: public ZeroFinder
{
  const GlidePolar &polar;

public:
  /**
   * Constructor.
   *
   * @param _polar Glide polar to optimise
   * @param vmax Maximum speed to search (m/s)
   *
   * @return Initialised object (no search yet)
   */
  GlidePolarMinSink(const GlidePolar &_polar, const double vmax) noexcept
    :ZeroFinder(1, vmax, TOLERANCE_MIN_SINK),
     polar(_polar)
  {
  }

  double f(const double V) noexcept override {
    return polar.SinkRate(V);
  }
};
#endif

void 
GlidePolar::UpdateMinSink() noexcept
{
#if 0
  // this method to be used if polar is not parabolic
  GlidePolarMinSink gpminsink(*this, max_cruise_speed);
  min_sink_speed = gpminsink.find_min(min_sink_speed);
#else
  assert(polar.IsValid());

  min_sink_speed = std::min(max_cruise_speed,
                            -0.5 * polar.b / polar.a * density_ratio);
  min_sink_rate = SinkRate(min_sink_speed);
#endif

  UpdateMacCreadySpeed();
}

bool
GlidePolar::IsGlidePossible(const GlideState &task) const noexcept
{
  if (task.altitude_difference <= 0)
    return false;

  // broad test assuming tailwind at best LD (best case)
  if ((mc_speed + task.wind.norm) * task.altitude_difference
      < task.vector.distance * mc_sink_rate)
    return false;

  return true;
}

/**
 * Finds speed to fly for a given MacCready setting
 * Intended to be used temporarily.
 *
 * This finds the speed that maximises the glide angle over the ground
 */
class GlidePolarSpeedToFly final : public ZeroFinder {
  static constexpr double TOLERANCE_DOLPHIN = 0.0001;

  const GlidePolar &polar;
  const double m_net_sink_rate;
  const double m_head_wind;

public:
  /**
   * Constructor.
   *
   * @param _polar Glide polar to optimise
   * @param net_sink_rate Instantaneous netto sink rate (m/s), positive down
   * @param head_wind Head wind component (m/s)
   * @param vmin Minimum speed to search (m/s)
   * @param vmax Maximum speed to search (m/s)
   *
   * @return Initialised object (no search yet)
   */
  GlidePolarSpeedToFly(const GlidePolar &_polar, const double net_sink_rate,
                       const double head_wind, const double vmin,
                       const double vmax) :
    ZeroFinder(std::max(1., vmin - head_wind), vmax - head_wind,
               TOLERANCE_DOLPHIN),
    polar(_polar),
    m_net_sink_rate(net_sink_rate),
    m_head_wind(head_wind)
  {
  }

  /**
   * Glide ratio over ground function
   *
   * @param V Speed over ground (m/s)
   *
   * @return MacCready-adjusted inverse glide ratio over ground
   */
  double f(const double V) noexcept override {
    return (polar.MSinkRate(V + m_head_wind) + m_net_sink_rate) / V;
  }

  /**
   * Find best speed to fly
   *
   * @param Vstart Initial search speed (m/s)
   *
   * @return Speed to fly (m/s)
   */
  double solve(const double Vstart) {
    auto Vopt = find_min(Vstart);
    return Vopt + m_head_wind;
  }
};

double
GlidePolar::SpeedToFly(const double stf_sink_rate,
                       const double head_wind) const noexcept
{
  assert(IsValid());
  GlidePolarSpeedToFly gp_stf(*this, stf_sink_rate, head_wind, min_sink_speed,
                              max_cruise_speed);
  return gp_stf.solve(max_cruise_speed);
}

double
GlidePolar::SpeedToFly(const AircraftState &state,
                       const GlideResult &solution,
                       const bool block_stf) const noexcept
{
  assert(IsValid());

  double V_stf;
  const auto g_scaling = block_stf
    ? 1.
    : sqrt(fabs(state.g_load));

  if (!block_stf && (state.netto_vario > mc + min_sink_rate)) {
    // stop to climb
    V_stf = min_sink_speed;
  } else {
    const auto head_wind = GetMC() <= 0 && solution.IsDefined()
      ? solution.head_wind
      : 0.;
    const auto stf_sink_rate = block_stf
      ? 0.
      : -state.netto_vario;

    V_stf = SpeedToFly(stf_sink_rate, head_wind);
  }

  return std::max(min_sink_speed, V_stf * g_scaling);
}

double
GlidePolar::GetTotalMass() const noexcept
{
  return empty_mass + crew_mass + GetBallastLitres();
}

double
GlidePolar::GetWingLoading() const noexcept
{
  if (wing_area > 0)
    return GetTotalMass() / wing_area;

  return 0;
}

[[gnu::const]]
static double
FRiskFunction(const double x, const double k) noexcept
{
  return 2 / (1 + exp(-x * k)) - 1;
}

double
GlidePolar::GetRiskMC(double height_fraction,
                      const double riskGamma) const noexcept
{
  constexpr double low_limit = 0.1;
  constexpr double up_limit = 0.9;

  height_fraction = std::clamp(height_fraction, 0., 1.);

  if (riskGamma < low_limit)
    return mc;
  else if (riskGamma > up_limit)
    return height_fraction * mc;

  const auto k = 1. / (riskGamma * riskGamma) - 1;
  return mc * FRiskFunction(height_fraction, k) / FRiskFunction(1, k);
}

double
GlidePolar::GetBestGlideRatioSpeed(double head_wind) const noexcept
{
  assert(polar.IsValid());

  // altitude-corrected ground-speed polar: a'=a/DR, b'=b, c'=c*DR
  const auto a_alt = polar.a / density_ratio;
  const auto c_alt = polar.c * density_ratio;
  auto s = head_wind * head_wind +
    (mc + c_alt + polar.b * head_wind) / a_alt;
  if (s < 0)
    /* should never happen, but just in case */
    return GetMaxCruiseSpeed();

  return head_wind + sqrt(s);
}

double
GlidePolar::GetVTakeoff() const noexcept
{
  return GetMinSinkSpeed() / 2;
}

double
GlidePolar::GetLDOverGround(Angle track, SpeedVector wind) const noexcept
{
  if (wind.IsZero())
    return mc_glide_ratio;

  const auto c_theta = (wind.bearing.Reciprocal() - track).cos();

  /* convert the wind speed into some sort of "virtual L/D" to put it
     in relation to the polar's best L/D */
  const auto wind_ld = wind.norm / GetMacCreadySinkRate();

  Quadratic q(-2 * wind_ld * c_theta,
              Square(wind_ld) - Square(mc_glide_ratio));

  if (q.Check())
    return std::max(0., q.SolutionMax());

  return 0;
}

double
GlidePolar::GetLDOverGround(const AircraftState &state) const noexcept
{
  return GetLDOverGround(state.track, state.wind);
}

double
GlidePolar::GetNextLegEqThermal(double current_wind,
                                double next_wind) const noexcept
{
  assert(polar.IsValid());

  const auto no_wind_thermal =
      mc - (mc + mc_sink_rate) / mc_speed * current_wind;

  /* calculate coefficients of the polar shifted to the right
     by an amount equal to head wind (ground speed polar) */
  const PolarCoefficients s_polar(polar.a,
                                  polar.b + 2 * next_wind * polar.a,
                                  polar.c + next_wind *
                                  (next_wind * polar.a + polar.b));

  const auto v_opt = sqrt((s_polar.c + no_wind_thermal) / s_polar.a);
  const auto s_opt = v_opt * (v_opt * s_polar.a + s_polar.b) + s_polar.c;
  return no_wind_thermal + (s_opt + no_wind_thermal) / v_opt * next_wind;
}


double GlidePolar::GetAverageSpeed() const noexcept
{
  const double m = GetMC();
  if (m>0) {
    const double v = GetMacCreadySpeed();
    const double d_s = GetMacCreadySinkRate();
    const double rho = d_s/m;
    return v/(1+rho);
  } else
    return 0;
}
