// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "AirspaceWarningConfig.hpp"

#include <algorithm>

void
AirspaceWarningConfig::SetDefaults()
{
  warning_time = std::chrono::seconds{30};
  repetitive_sound = false;
  acknowledgement_time = std::chrono::seconds{30};
  altitude_warning_margin = 100;

  std::fill_n(class_warnings, unsigned(AIRSPACECLASSCOUNT), true);
  class_warnings[CLASSE] = false;
  class_warnings[CLASSF] = false;
  class_warnings[CLASSG] = false;
  class_warnings[AATASK] = false;
  class_warnings[FIS_SECTOR] = false;
  class_warnings[FIR] = false;

  clearance_enabled = false;

  /* Clearance is allowed by default only for airspace types only
     entered with an ATC clearance, and for typical glider and 
     sport areas "sector" airspace types.
     Everything else stays out: These are not typically used
     in a way that overrules overlapping airspaces, so using
     clearance on them is likely to be unintended.
     The user can still enable any class in the settings if
     required */
  std::fill_n(class_clearance_allowed, unsigned(AIRSPACECLASSCOUNT), false);

  static constexpr AirspaceClass clearable[] = {
    /* ATC clearance */
    CLASSA, CLASSB, CLASSC, CLASSD,
    CTR, TMA, CTA, ATZ, MATZ, TIZ, TIA, AWY, LTA, UTA,

    /* glider and sport areas */
    GLIDING_SECTOR, WAVE, TRA, TSA,
    AERIAL_SPORTING_RECREATIONAL, ASRA, VFR_SECTOR,
  };

  for (const AirspaceClass cls : clearable)
    class_clearance_allowed[cls] = true;
}
