// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "GlidePolarRenderer.hpp"
#include "ChartRenderer.hpp"
#include "ui/canvas/Canvas.hpp"
#include "Screen/Layout.hpp"
#include "Engine/GlideSolvers/GlidePolar.hpp"
#include "Units/Units.hpp"
#include "Language/Language.hpp"
#include "NMEA/ClimbHistory.hpp"
#include "Formatter/UserUnits.hpp"
#include "util/StaticString.hxx"
#include "util/UTF8.hpp"
#include "GlidePolarInfoRenderer.hpp"

#include <fmt/format.h>

void
GlidePolarCaption(char *sTmp, size_t buffer_size,
                  const GlidePolar &glide_polar)
{
  if (sTmp == nullptr || buffer_size == 0)
    return;

  if (!glide_polar.IsValid()) {
    *sTmp = '\0';
    return;
  }

  const auto mc =
    FormatUserVerticalSpeed(glide_polar.GetMC(), true, false);

  /* Portrait info area is five lines.  Landscape uses the side panel. */
  const char *const format = Layout::landscape
    ? "{}:\r\n  {}\r\n  at {} {}\r\n  {} {}\r\n\r\n{}:\r\n  {:.2f} {}\r\n  at {} {}"
    : "{}:\r\n  {} at {} {}\r\n  {} {}\r\n{}:\r\n  {:.2f} {} at {} {}";

  auto result = fmt::format_to_n(sTmp, buffer_size - 1, fmt::runtime(format),
                                 _("L/D"),
                                 (int)glide_polar.GetMacCreadyGlideRatio(),
                                 (int)Units::ToUserSpeed(
                                   glide_polar.GetMacCreadySpeed()),
                                 Units::GetSpeedName(),
                                 _("MC"),
                                 mc.c_str(),
                                 _("Min. sink"),
                                 (double)Units::ToUserVSpeed(
                                   glide_polar.GetMinSinkRate()),
                                 Units::GetVerticalSpeedName(),
                                 (int)Units::ToUserSpeed(
                                   glide_polar.GetMinSinkSpeed()),
                                 Units::GetSpeedName());
  *result.out = '\0';
  CropIncompleteUTF8(sTmp);
}

void
RenderGlidePolar(Canvas &canvas, const PixelRect rc,
                 const ChartLook &chart_look,
                 const ClimbHistory &climb_history,
                 const GlidePolar &glide_polar,
                 bool over_mtow)
{
  ChartRenderer chart(chart_look, canvas, rc);
  chart.SetXLabel("V", Units::GetSpeedName());
  chart.SetYLabel("w", Units::GetVerticalSpeedName());
  chart.Begin();

  if (!glide_polar.IsValid()) {
    chart.DrawNoData();
    chart.Finish();
    return;
  }

  const auto MACCREADY = glide_polar.GetMC();
  const auto s_min = -glide_polar.GetSinkRateAtMaxCruise();
  const auto vmin = glide_polar.GetMinSinkSpeed();
  const auto vmax = glide_polar.GetMaxCruiseSpeed();

  chart.ScaleYFromValue(MACCREADY);
  chart.ScaleYFromValue(s_min);
  chart.ScaleXFromValue(vmin);
  chart.ScaleXFromValue(vmax);

  chart.DrawXGrid(Units::ToSysSpeed(10), 10, ChartRenderer::UnitFormat::NUMERIC);
  chart.DrawYGrid(Units::ToSysVSpeed(1), 1, ChartRenderer::UnitFormat::NUMERIC);

  // draw dolphin speed command
  auto w = glide_polar.GetMinSinkRate()+MACCREADY;
  bool inrange = true;
  auto v_dolphin_last = vmin;
  auto w_dolphin_last = MACCREADY;
  double v_dolphin_last_l = 0;
  double w_dolphin_last_l = 0;
  do {
    w += s_min*0.05;
    auto v_dolphin = glide_polar.SpeedToFly(-w, 0);
    auto w_dolphin = -glide_polar.SinkRate(v_dolphin)+w;
    inrange = w_dolphin > s_min;
    if ((v_dolphin > v_dolphin_last) && inrange) {
      chart.DrawLine({v_dolphin_last, w_dolphin_last},
                     {v_dolphin, w_dolphin},
                     ChartLook::STYLE_REDTHICKDASH);
      v_dolphin_last = v_dolphin;
      w_dolphin_last = w_dolphin;
      if ((w_dolphin < 0.8*s_min) && (w_dolphin_last_l >= 0)) {
        v_dolphin_last_l = v_dolphin;
        w_dolphin_last_l = w_dolphin;
      }
    }
  } while (inrange);

  // draw glide polar and climb rate history
  double v0 = 0;
  bool v0valid = false;
  double i0 = 0;

  const auto dv = (vmax-vmin)/50;
  for (auto i = vmin; i <= vmax; i+= dv) {
    auto sinkrate0 = -glide_polar.SinkRate(i);
    auto sinkrate1 = -glide_polar.SinkRate(i+dv);
    chart.DrawLine({i, sinkrate0}, {i + dv, sinkrate1},
                   ChartLook::STYLE_BLACK);

    if (climb_history.Check(i)) {
      auto v1 = climb_history.Get(i);

      if (v0valid)
        chart.DrawLine({i0, v0}, {i, v1}, ChartLook::STYLE_BLUE);

      v0 = v1;
      i0 = i;
      v0valid = true;
    }
  }

  // draw best L/D line
  auto sb = -glide_polar.GetMacCreadySinkRate();
  auto slope = (sb - MACCREADY) / glide_polar.GetMacCreadySpeed();

  chart.DrawLine({vmin, MACCREADY + slope * vmin},
                 {vmax, MACCREADY + slope * vmax},
                 ChartLook::STYLE_BLUETHINDASH);

  // draw labels and other overlays

  double vv = 0.9*vmax+0.1*vmin;
  chart.DrawLabel({vv, -glide_polar.SinkRate(vv)}, "Polar");
  vv = 0.8*vmax+0.2*vmin;
  chart.DrawLabel({vv, MACCREADY + slope * vv}, "Best glide");
  chart.DrawLabel({v_dolphin_last_l, w_dolphin_last_l},"Dolphin");

  RenderGlidePolarInfo(canvas, rc, chart_look, glide_polar, over_mtow);

  chart.Finish();
}
