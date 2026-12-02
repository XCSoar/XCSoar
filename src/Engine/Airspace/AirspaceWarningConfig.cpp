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

  std::fill_n(class_clearance_allowed, unsigned(AIRSPACECLASSCOUNT), true);
  class_clearance_allowed[FIR] = false;
  class_clearance_allowed[UIR] = false;
  class_clearance_allowed[FIS_SECTOR] = false;

  /* Restrictions, and airspace whose kind is not known.  A large
     restricted area often contains smaller airspace that is active
     when the large one is not, and clearing it would silence that
     airspace too. */
  class_clearance_allowed[OTHER] = false;
  class_clearance_allowed[RESTRICTED] = false;
  class_clearance_allowed[PROHIBITED] = false;
  class_clearance_allowed[DANGER] = false;
  class_clearance_allowed[NOGLIDER] = false;
  class_clearance_allowed[UNCLASSIFIED] = false;
  class_clearance_allowed[ALERT] = false;
  class_clearance_allowed[WARNING] = false;
  class_clearance_allowed[PROTECTED] = false;
  class_clearance_allowed[HTZ] = false;
  class_clearance_allowed[TRP] = false;
  class_clearance_allowed[OVERFLIGHT_RESTRICTION] = false;
  class_clearance_allowed[MRT] = false;
  class_clearance_allowed[TFR] = false;
  class_clearance_allowed[NOTAM] = false;
  class_clearance_allowed[NONE] = false;

  /* Zones that ask for equipment or identification, routes, and
     large areas that need no clearance.  Several of them contain
     CTRs and other airspace that clearing would silence. */
  class_clearance_allowed[AATASK] = false;
  class_clearance_allowed[CLASSE] = false;
  class_clearance_allowed[CLASSF] = false;
  class_clearance_allowed[TMZ] = false;
  class_clearance_allowed[CLASSG] = false;
  class_clearance_allowed[RMZ] = false;
  class_clearance_allowed[ADIZ] = false;
  class_clearance_allowed[MTR] = false;
  class_clearance_allowed[MTA] = false;
  class_clearance_allowed[ACC_SECTOR] = false;
  class_clearance_allowed[TRAFR] = false;
  class_clearance_allowed[TRZ] = false;
  class_clearance_allowed[VFR_ROUTE] = false;
}
