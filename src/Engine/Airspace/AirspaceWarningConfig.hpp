// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "AirspaceClass.hpp"

#include <cassert>
#include <chrono>

struct AirspaceWarningConfig
{
  using Duration = std::chrono::duration<unsigned>;

  /** Warning time before airspace entry */
  Duration warning_time;

  /** Enable repetitive sound */
  bool repetitive_sound;

  /** Time an acknowledgement will persist before a warning is reissued */
  Duration acknowledgement_time;

  /** Altitude margin (m) outside of which to not display airspace for auto mode */
  unsigned altitude_warning_margin;

  /** Class-specific warning flags */
  bool class_warnings[AIRSPACECLASSCOUNT];

  /**
   * Allow granting clearance at all. While false, no airspace can
   * be cleared, and existing clearances are revoked.
   */
  bool clearance_enabled;

  /**
   * Class-specific permission for the "set clearance" function. When
   * false, the user cannot grant a clearance for an airspace of this
   * class. Defaults to false for information regions (FIR, UIR,
   * FIS_SECTOR), restrictions (restricted, prohibited, danger and
   * similar areas, NOTAMs), airspace of unknown kind, and zones,
   * routes and large areas clearance is not typically used with
   * (TMZ, RMZ, Class E-G and similar).
   */
  bool class_clearance_allowed[AIRSPACECLASSCOUNT];

  void SetDefaults();

  bool IsClassEnabled(AirspaceClass cls) const {
    assert((unsigned)cls < AIRSPACECLASSCOUNT);

    return class_warnings[(unsigned)cls];
  }

  bool IsClassClearanceAllowed(AirspaceClass cls) const {
    assert((unsigned)cls < AIRSPACECLASSCOUNT);

    return class_clearance_allowed[(unsigned)cls];
  }
};
