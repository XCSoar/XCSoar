// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ContestStatusPanel.hpp"
#include "Engine/Contest/ContestStatistics.hpp"
#include "Engine/Contest/Solvers/Contests.hpp"
#include "Engine/Contest/Solvers/WeglideFree.hpp"
#include "Engine/Contest/Settings.hpp"
#include "Formatter/UserUnits.hpp"
#include "Formatter/TimeFormatter.hpp"
#include "Interface.hpp"
#include "Language/Language.hpp"
#include "util/StaticString.hxx"

#include <algorithm>
#include <cassert>

/* the contest, its handicap and score, one row per leg between the
   points of a contest solution, then the total */
static constexpr unsigned CONTEST_ROW = 0;
static constexpr unsigned HANDICAP_ROW = 1;
static constexpr unsigned SCORE_ROW = 2;
static constexpr unsigned FIRST_LEG_ROW = 3;
static constexpr unsigned MAX_LEGS = ContestTraceVector::capacity() - 1;
static constexpr unsigned TOTAL_ROW = FIRST_LEG_ROW + MAX_LEGS;
static constexpr unsigned TIME_ROW = TOTAL_ROW + 1;

/* the bars keep the numbers apart better than commas, which some
   locales use as the decimal separator */
static void
FormatLeg(StaticString<64> &buffer, double distance,
          ContestTracePoint::Duration time) noexcept
{
  buffer = FormatUserDistanceSmart(distance).c_str();
  if (time.count() > 0)
    buffer.AppendFormat(" | %s",
                        FormatUserTaskSpeed(distance / time.count()).c_str());
}

void
ContestStatusPanel::Refresh() noexcept
{
  const ContestSettings &settings =
    CommonInterface::GetComputerSettings().contest;
  const ContestStatistics &stats = CommonInterface::Calculated().contest_stats;

  StaticString<64> buffer;

  /* with scoring off or set to none, the statistics keep the last
     contest's results */
  const bool scoring = settings.enable && settings.contest != Contest::NONE;

  SetText(CONTEST_ROW, scoring
          ? ContestToString(settings.contest)
          : _("Off"));

  buffer.Format("%u", settings.handicap);
  SetText(HANDICAP_ROW, buffer);

  if (!scoring)
    SetText(SCORE_ROW, "");
  else if (settings.contest == Contest::WEGLIDE_FREE) {
    /* the distance score and the bonus WeglideFree adds up; a sum
       below the minimum scores 0 there, and the best result is then
       the distance alone, but the pilot is to see how far it is */
    const double distance = stats.GetResult(0).score;
    const double bonus = std::max(stats.GetResult(1).score,
                                  stats.GetResult(2).score);
    const double total = stats.GetResult(3).score;
    buffer.clear();
    if (distance > 0) {
      buffer.Format("%.1f %s (%.1f + %.1f)",
                    total > 0 ? total : distance + bonus, _("pts"),
                    distance, bonus);
      if (total <= 0) {
        buffer.append(" | ");
        /* TRANSLATORS: after a WeGlide score that is not counted yet;
           %u is the lowest score WeGlide counts */
        buffer.AppendFormat(_("minimum %u pts"),
                            unsigned(WeglideFree::MIN_SCORE));
      }
    }
    SetText(SCORE_ROW, buffer);
  } else {
    /* the score the contest InfoBoxes show */
    const ContestResult &scored =
      stats.GetResult(settings.contest == Contest::OLC_LEAGUE ? 0 : -1);
    buffer.clear();
    if (scored.IsDefined()) {
      buffer.Format("%.1f %s", scored.score, _("pts"));

      /* the classic and the FAI triangle score OLCPlus adds up */
      if (settings.contest == Contest::OLC_PLUS)
        buffer.AppendFormat(" (%.1f + %.1f)", stats.GetResult(0).score,
                            stats.GetResult(1).score);
    }
    SetText(SCORE_ROW, buffer);
  }

  const int index = GetMainContestSolution(settings.contest);
  const ContestResult &result = stats.GetResult(index);
  const ContestTraceVector &solution = stats.GetSolution(index);

  /* an undefined result may still have the path of an old one */
  const bool defined = scoring && result.IsDefined() &&
    solution.size() > 1;
  unsigned n_legs = 0;

  if (defined && result.triangle) {
    /* the first and the last point, then the three corners */
    assert(solution.size() == 5);

    /* the edges 1-2, 2-3 and 3-1 between the corners; the last one
       was not flown in that direction, so no edge has a speed */
    for (; n_legs < 3; ++n_legs) {
      const auto &from = solution[n_legs + 1];
      const auto &to = solution[n_legs < 2 ? n_legs + 2 : 1];
      SetText(FIRST_LEG_ROW + n_legs,
              FormatUserDistanceSmart(from.DistanceTo(to.GetLocation())));
    }
  }

  /* any other path: the legs between its points, from i to j */
  const unsigned n_points = defined && !result.triangle
    ? solution.size()
    : 0;
  for (unsigned i = 0, j = 1; j < n_points; ++j) {
    const auto &from = solution[i];
    const auto &to = solution[j];
    if (!to.IsNewerThan(from))
      /* OLC League repeats a point when it finds too few */
      continue;

    i = j;

    FormatLeg(buffer, from.DistanceTo(to.GetLocation()),
              to.DeltaTime(from));

    if (to.predicted)
      /* TRANSLATORS: in place of the altitude at the end of a contest
         leg whose end is the predicted arrival at the next task
         point, not a recorded fix */
      buffer.AppendFormat(" | %s", _("predicted"));
    else
      /* the altitude at the end of the leg */
      buffer.AppendFormat(" | %s",
                          FormatUserAltitude(to.GetAltitude()).c_str());

    SetText(FIRST_LEG_ROW + n_legs, buffer);
    ++n_legs;
  }

  for (unsigned i = 0; i < MAX_LEGS; ++i)
    SetRowAvailable(FIRST_LEG_ROW + i, i < n_legs);

  /* the result's own distance, speed and time, as on the analysis
     page; the time has its own row, as the third value of a leg row
     is an altitude */
  SetRowAvailable(TOTAL_ROW, n_legs > 0);
  SetRowAvailable(TIME_ROW, n_legs > 0 && result.time.count() > 0);
  if (n_legs > 0) {
    buffer = FormatUserDistanceSmart(result.distance).c_str();
    if (result.time.count() > 0) {
      buffer.AppendFormat(" | %s",
                          FormatUserTaskSpeed(result.GetSpeed()).c_str());
      SetText(TIME_ROW, FormatSignedTimeHHMM(result.time));
    }
    SetText(TOTAL_ROW, buffer);
  }
}

void
ContestStatusPanel::Prepare([[maybe_unused]] ContainerWindow &parent,
                            [[maybe_unused]] const PixelRect &rc) noexcept
{
  AddReadOnly(_("Contest"));
  AddReadOnly(_("Handicap"));
  AddReadOnly(_("Score"));

  StaticString<32> label;
  for (unsigned i = 0; i < MAX_LEGS; ++i) {
    /* TRANSLATORS: %u is the number of a leg of the contest path,
       counted from 1 */
    label.Format(_("Leg %u"), i + 1);
    AddReadOnly(label);
  }

  /* TRANSLATORS: sum of all legs of the contest path */
  AddReadOnly(_("Total"));

  /* TRANSLATORS: duration of the contest path */
  AddReadOnly(C_("Status", "Time"));
}

void
ContestStatusPanel::Show(const PixelRect &rc) noexcept
{
  CommonInterface::GetLiveBlackboard().AddListener(rate_limiter);
  StatusPanel::Show(rc);
}

void
ContestStatusPanel::Hide() noexcept
{
  StatusPanel::Hide();
  CommonInterface::GetLiveBlackboard().RemoveListener(rate_limiter);
  rate_limiter.Cancel();
}

void
ContestStatusPanel::OnCalculatedUpdate(
  [[maybe_unused]] const MoreData &basic,
  [[maybe_unused]] const DerivedInfo &calculated)
{
  Refresh();
}
