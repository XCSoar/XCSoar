// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "InfoBoxes/Content/Thermal.hpp"
#include "InfoBoxes/Content/ShowAnalysis.hpp"
#include "InfoBoxes/Data.hpp"
#include "Units/Units.hpp"
#include "Formatter/UserUnits.hpp"
#include "Formatter/TimeFormatter.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "UIGlobals.hpp"
#include "Look/Look.hpp"
#include "Renderer/ClimbPercentRenderer.hpp"
#include "Input/InputEvents.hpp"
#include "PageActions.hpp"
#include "UIState.hpp"

static void
SetVSpeed(InfoBoxData &data, double value) noexcept
{
  char buffer[32];
  FormatUserVerticalSpeed(value, buffer, false);
  data.SetValue(buffer[0] == '+' ? buffer + 1 : buffer);
  data.SetValueUnit(Units::current.vertical_speed_unit);
}

void
UpdateInfoBoxVario(InfoBoxData &data) noexcept
{
  SetVSpeed(data, CommonInterface::Basic().FilteredBruttoVario());
}

void
UpdateInfoBoxVarioNetto(InfoBoxData &data) noexcept
{
  SetVSpeed(data, CommonInterface::Basic().FilteredNettoVario());
}

void
UpdateInfoBoxThermal30s(InfoBoxData &data) noexcept
{
  SetVSpeed(data, CommonInterface::Calculated().average);

  // Set Color (red/black)
  data.SetValueColor(2 * CommonInterface::Calculated().average <
      CommonInterface::Calculated().common_stats.current_risk_mc ? 1 : 0);
  data.SetCommentFromVerticalSpeed(CommonInterface::Calculated().current_thermal.lift_rate);
}

void
UpdateInfoBoxThermalLastAvg(InfoBoxData &data) noexcept
{
  const OneClimbInfo &thermal = CommonInterface::Calculated().last_thermal;
  if (!thermal.IsDefined()) {
    data.SetInvalid();
    return;
  }

  SetVSpeed(data, thermal.lift_rate);

  const auto seconds =
    std::chrono::duration_cast<std::chrono::seconds>(thermal.duration);
  StaticString<16> duration_buffer;
  duration_buffer.Format("%u s", static_cast<unsigned>(seconds.count()));
  data.SetComment(duration_buffer);
}

void
UpdateInfoBoxThermalLastGain(InfoBoxData &data) noexcept
{
  const OneClimbInfo &thermal = CommonInterface::Calculated().last_thermal;
  if (!thermal.IsDefined()) {
    data.SetInvalid();
    return;
  }

  data.SetValueFromAltitude(thermal.gain);
  data.SetCommentFromVerticalSpeed(thermal.lift_rate);
}

void
UpdateInfoBoxThermalLastTime(InfoBoxData &data) noexcept
{
  const OneClimbInfo &thermal = CommonInterface::Calculated().last_thermal;
  if (!thermal.IsDefined()) {
    data.SetInvalid();
    return;
  }

  data.SetValueFromTimeTwoLines(thermal.duration);
  data.SetCommentFromVerticalSpeed(thermal.lift_rate);
}

void
UpdateInfoBoxThermalAllAvg(InfoBoxData &data) noexcept
{
  if (CommonInterface::Calculated().time_circling.count() <= 0) {
    data.SetInvalid();
    return;
  }

  SetVSpeed(data, CommonInterface::Calculated().total_height_gain /
            CommonInterface::Calculated().time_circling.count());
}

void
UpdateInfoBoxThermalAvg(InfoBoxData &data) noexcept
{
  const OneClimbInfo &thermal = CommonInterface::Calculated().current_thermal;
  if (!thermal.IsDefined()) {
    data.SetInvalid();
    return;
  }

  SetVSpeed(data, thermal.lift_rate);

  /* Red below two thirds of the MacCready setting. Orange once this
     climb is no longer better than that setting. Set every time:
     UpdateContent() keeps the previous colour. */
  const double risk_mc =
    CommonInterface::Calculated().common_stats.current_risk_mc;
  unsigned color = 0;
  if (thermal.lift_rate * 1.5 < risk_mc)
    color = 1;
  else if (thermal.lift_rate <= risk_mc)
    color = InfoBoxData::COLOR_ORANGE;
  data.SetValueColor(color);
}

void
UpdateInfoBoxThermalGain(InfoBoxData &data) noexcept
{
  const OneClimbInfo &thermal = CommonInterface::Calculated().current_thermal;
  if (!thermal.IsDefined()) {
    data.SetInvalid();
    return;
  }

  data.SetValueFromAltitude(thermal.gain);
}

void
UpdateInfoBoxThermalTime(InfoBoxData &data) noexcept
{
    const OneClimbInfo& thermal = CommonInterface::Calculated().current_thermal;
    if (!thermal.IsDefined()) {
        data.SetInvalid();
        return;
    }
    data.SetValueFromTimeTwoLines(thermal.duration);
}


void
UpdateInfoBoxThermalRatio(InfoBoxData &data) noexcept
{
  // Set Value

  if (CommonInterface::Calculated().circling_percentage < 0)
    data.SetInvalid();
  else {
    data.SetValueFromPercent(CommonInterface::Calculated().circling_percentage);
    data.SetCommentFromPercent(CommonInterface::Calculated().circling_climb_percentage);
  }
}

void
UpdateInfoBoxNonCirclingClimbRatio(InfoBoxData &data) noexcept
{
  // Set Value

  if (CommonInterface::Calculated().noncircling_climb_percentage < 0)
    data.SetInvalid();
  else
    data.SetValueFromPercent(CommonInterface::Calculated().noncircling_climb_percentage);
}

void
UpdateInfoBoxVarioDistance(InfoBoxData &data) noexcept
{
  if (!CommonInterface::Calculated().task_stats.task_valid) {
    data.SetInvalid();
    return;
  }

  SetVSpeed(data,
            CommonInterface::Calculated().task_stats.total.vario.get_value());

  // Set Color (red/black)
  data.SetValueColor(CommonInterface::Calculated().task_stats.total.vario.get_value() < 0 ? 1 : 0);
}


void
UpdateInfoBoxNextLegEqThermal(InfoBoxData &data) noexcept
{
  const auto &calculated = CommonInterface::Calculated();
  const auto next_leg_eq_thermal = calculated.next_leg_eq_thermal;
  if (next_leg_eq_thermal < 0) {
    data.SetInvalid();

    if (!calculated.wind_available)
      data.SetComment(_("no wind"));

    return;
  }

  SetVSpeed(data, next_leg_eq_thermal);

  const auto next_leg_eq_thermal_inverse =
    calculated.next_leg_eq_thermal_inverse;
  if (next_leg_eq_thermal_inverse >= 0)
    data.SetCommentFromVerticalSpeed(next_leg_eq_thermal_inverse, false);
  else
    data.SetCommentInvalid();
}

void
UpdateInfoBoxCircleDiameter(InfoBoxData &data) noexcept
{
  if (!CommonInterface::Basic().airspeed_available.IsValid()) {
    data.SetInvalid();
    return;
  }

  const Angle turn_rate =
    CommonInterface::Calculated().turn_rate_heading_smoothed.Absolute();

  // deal with div zero and small turn rates
  if (turn_rate < Angle::Degrees(1)) {
    data.SetInvalid();
    return;
  }

  const auto circle_diameter = CommonInterface::Basic().true_airspeed
     / turn_rate.Radians()
     * 2; // convert turn rate to radians/s and double it to get estimated circle diameter

  if (circle_diameter > 2000) { // arbitrary estimated that any diameter bigger than 2km will not be interesting
    data.SetInvalid();
    return;
  }

  char buffer[32];
  Unit unit = FormatSmallUserDistance(buffer, circle_diameter, false, 0);
  data.SetValue (buffer);
  data.SetValueUnit(unit);

  const auto circle_duration =
    Angle::FullCircle().Native() / turn_rate.Native();

  StaticString<16> duration_buffer;
  duration_buffer.Format("%u s", int(circle_duration));
  data.SetComment(duration_buffer);
}

InfoBoxContentThermalAssistant::InfoBoxContentThermalAssistant() noexcept
  :renderer(UIGlobals::GetLook().thermal_assistant_gauge, 0, true) {}

void
InfoBoxContentThermalAssistant::Update(InfoBoxData &data) noexcept
{
  const auto &basic = CommonInterface::Basic();
  const auto &calculated = CommonInterface::Calculated();

  if (!calculated.circling) {
    data.SetInvalid();
    return;
  }

  data.SetCustom(basic.location_available.ToInteger() +
                 basic.attitude.heading_available.ToInteger());

  renderer.Update(basic.attitude, calculated);
}

void
InfoBoxContentThermalAssistant::OnCustomPaint(Canvas &canvas,
                                              const PixelRect &rc)noexcept 
{
  renderer.UpdateLayout(rc);
  renderer.Paint(canvas);
}

bool
InfoBoxContentThermalAssistant::HandleClick() noexcept
{
  const auto &pages = CommonInterface::GetUIState().pages;
  if (pages.special_page.IsDefined() && pages.special_page.main == PageLayout::Main::THERMAL_ASSISTANT) {
    PageActions::Restore();
  } else {
	InputEvents::eventThermalAssistant("");
  }

  return true;
}

void
InfoBoxContentClimbPercent::OnCustomPaint(Canvas &canvas, const PixelRect &rc)noexcept 
{
  const Look &look = UIGlobals::GetLook();
  ClimbPercentRenderer renderer(look.circling_percent);
  renderer.Draw(CommonInterface::Calculated(),
                canvas, rc,
                look.info_box.inverse);
}

void
InfoBoxContentClimbPercent::Update(InfoBoxData &data) noexcept
{
  const auto &basic = CommonInterface::Basic();

  // TODO: use an appropriate digest
  data.SetCustom(basic.location_available.ToInteger());
}

bool
InfoBoxContentClimbPercent::HandleClick() noexcept
{
  return ShowAnalysis(AnalysisPage::CLIMB);
}

void
InfoBoxContentThermalRatio::Update(InfoBoxData &data) noexcept
{
  UpdateInfoBoxThermalRatio(data);
}

bool
InfoBoxContentThermalRatio::HandleClick() noexcept
{
  return ShowAnalysis(AnalysisPage::CLIMB);
}
