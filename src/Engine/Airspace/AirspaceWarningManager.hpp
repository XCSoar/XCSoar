// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project
 
#pragma once

#include "AirspaceWarning.hpp"
#include "AirspaceWarningConfig.hpp"
#include "Util/AircraftStateFilter.hpp"
#include "Geo/GeoPoint.hpp"
#include "time/FloatDuration.hxx"
#include "util/Serial.hpp"

#include <list>
#include <string>
#include <string_view>
#include <unordered_set>

class TaskStats;
class GlidePolar;
class Airspaces;
class FlatProjection;
class AirspaceAircraftPerformance;

/**
 * Class to detect and track airspace warnings
 *
 * Several types of airspace checks are performed:
 * - Interior (whether aircraft is inside the airspace)
 * - Glide polar (short range predicted warning based on MacCready performance)
 * - Cruise Filter (medium range predicted warning based on low pass filtered state)
 * - Climb Filter (longer range predicted warning based on low pass filtered state)
 * - Task (longer range predicted warning based on current leg of task)
 *
 */
class AirspaceWarningManager {
  AirspaceWarningConfig config;

  const Airspaces &airspaces;

  FloatDuration prediction_time_glide;
  FloatDuration prediction_time_filter;

  AircraftStateFilter cruise_filter;
  AircraftStateFilter circling_filter;

  using AirspaceWarningList = std::list<AirspaceWarning>;

  struct TransparentStringHash {
    using is_transparent = void;

    std::size_t operator()(std::string_view s) const noexcept {
      return std::hash<std::string_view>{}(s);
    }
  };

  struct TransparentStringEqual {
    using is_transparent = void;

    bool operator()(std::string_view a, std::string_view b) const noexcept {
      return a == b;
    }
  };

  AirspaceWarningList warnings;

  /** Aircraft position from the last Update(). */
  GeoPoint last_location = GeoPoint::Invalid();
  double last_altitude = 0;
  double last_altitude_agl = 0;
  /** Climb rate (m/s) from the last Update(). Positive is up. */
  double last_vario = 0;

  /**
   * NOTAM areas are removed and re-created when the NOTAM list is refreshed,
   * so #warnings cannot match the new #AbstractAirspace by pointer.  "Ack
   * day" and "cleared" for NOTAM are also keyed by NOTAM number
   * (#GetStationName()) so they survive updates.
   */
  std::unordered_set<std::string, TransparentStringHash,
                     TransparentStringEqual> notam_day_ack_by_station;

  /**
   * Airspaces acknowledged for the day, by object address. Survives
   * warning deletion and a replay time jump. An address leaves this
   * set when that object leaves the database, so a reused address
   * does not inherit the acknowledgement. NOTAM Ack Day is also
   * keyed by NOTAM number.
   */
  std::unordered_set<const AbstractAirspace *> ack_day_airspaces;

  /** Database generation last reconciled with #ack_day_airspaces. */
  Serial ack_day_airspace_serial;
  std::unordered_set<std::string, TransparentStringHash,
                     TransparentStringEqual> notam_day_cleared_by_station;

  /**
   * This number is incremented each time this object is modified.
   */
  Serial serial;

public:
  using const_iterator = AirspaceWarningList::const_iterator;

  /**
   * Default constructor
   * 
   * @param airspaces Store of airspaces
   *
   * @return Initialised object
   */
  AirspaceWarningManager(const AirspaceWarningConfig &_config,
                         const Airspaces &_airspaces);

  AirspaceWarningManager(const AirspaceWarningManager &) = delete;

  [[gnu::pure]]
  const FlatProjection &GetProjection() const;

  const AirspaceWarningConfig &GetConfig() const {
    return config;
  }

  void SetConfig(const AirspaceWarningConfig &_config);

  /**
   * Returns a serial for the current state.  The serial gets
   * incremented each time the a warning or the list of warnings is
   * modified.
   */
  Serial GetSerial() const noexcept {
    return serial;
  }

  /**
   * Reset warning list and filter (as in new flight)
   *
   * @param state State to reset filter to
   */
  void Reset(const AircraftState& state);

  /**
   * Perform predictions and interior search to update warning list If
   * not in circling mode, the prediction based on the state filter
   * predictor not used, since a long term prediction is not valid
   * if in cruise mode.
   *
   * @param state Current aircraft state
   * @param circling Whether aircraft is circling
   * @param dt Time step since last update
   *
   * @return True if warnings changed
   */
  bool Update(const AircraftState &state, const GlidePolar &glide_polar,
              const TaskStats &task_stats,
              bool circling, std::chrono::duration<unsigned> dt);

  /**
   * Adjust time of glide predictor
   *
   * @param the_time New time (s)
   */
  void SetPredictionTimeGlide(FloatDuration time) noexcept;

  /**
   * Adjust time of state predictor.  Also updates filter time constant
   *
   * @param the_time New time (s)
   */
  void SetPredictionTimeFilter(FloatDuration time) noexcept;

  /**
   * Find corresponding airspace warning item in store for an airspace
   *
   * @param airspace Airspace to find warning for
   *
   * @return Reference to airspace warning item
   */
  AirspaceWarning &GetWarning(ConstAirspacePtr airspace);

  /**
   * Find corresponding airspace warning item in store by airspace
   *
   * @param airspace Airspace to find warning for
   *
   * @return Pointer to airspace warning item (or nullptr if not found)
   */
  AirspaceWarning *GetWarningPtr(const AbstractAirspace &airspace) noexcept;

  /**
   * Return new corresponding airspace warning item in store by airspace
   *
   * @param airspace Airspace for which to create warning for
   *
   * @return Pointer to airspace warning item (or nullptr if not found)
   */
  AirspaceWarning *GetNewWarningPtr(ConstAirspacePtr airspace);

  const AirspaceWarning *GetWarningPtr(const AbstractAirspace &airspace) const noexcept {
    return const_cast<AirspaceWarningManager *>(this)
      ->GetWarningPtr(airspace);
  }

  /**
   * Test whether warning list is empty
   *
   * @return True if no warnings in list
   */
  [[gnu::pure]]
  bool empty() const {
    return warnings.empty();
  }

  /**
   * Clear all warnings
   */
  void clear() {
    ++serial;
    warnings.clear();
    notam_day_ack_by_station.clear();
    notam_day_cleared_by_station.clear();
    ack_day_airspaces.clear();
  }

  /**
   * Acknowledge all active warnings
   */
  void AcknowledgeAll();

  /**
   * Return size of warning list
   *
   * @return Number of items in warning list
   */
  AirspaceWarningList::size_type size() const {
    return warnings.size();
  }

  [[gnu::pure]]
  const_iterator begin() const {
    return warnings.begin();
  }

  [[gnu::pure]]
  const_iterator end() const {
    return warnings.end();
  }

  /**
   * Acknowledge an airspace warning or airspace inside (depending on
   * the state).
   */
  void Acknowledge(ConstAirspacePtr airspace) noexcept;

  /**
   * Acknowledge an airspace warning
   *
   * @param airspace The airspace subject
   * @param set Whether to set or cancel acknowledgement
   */
  void AcknowledgeWarning(ConstAirspacePtr airspace,
                          const bool set = true);

  /**
   * Acknowledge an airspace inside
   *
   * @param airspace The airspace subject
   * @param set Whether to set or cancel acknowledgement
   */
  void AcknowledgeInside(ConstAirspacePtr airspace,
                         const bool set = true);

  /**
   * Acknowledge all warnings for airspace for whole day
   *
   * @param airspace The airspace subject
   * @param set Whether to set or cancel acknowledgement
   */
  void AcknowledgeDay(ConstAirspacePtr airspace,
                      const bool set = true);

  /**
   * Returns whether the given airspace is acknowledged for the whole day
   *
   * @param airspace The airspace subject
   */
  [[gnu::pure]]
  bool GetAckDay(const AbstractAirspace &airspace) const noexcept;

  /**
   * Set or revoke clearance for an airspace for the whole day.
   * Setting does nothing while clearance is switched off in the
   * configuration; revoking always works.
   *
   * @param airspace The airspace subject
   * @param set Whether to set or revoke clearance
   * @return false if setting was refused because clearance is
   * switched off
   */
  bool SetCleared(ConstAirspacePtr airspace,
                  bool set = true);

  /**
   * Returns whether the given airspace has clearance for the day
   *
   * @param airspace The airspace subject
   */
  [[gnu::pure]]
  bool GetCleared(const AbstractAirspace &airspace) const noexcept;

  /**
   * Returns true if this airspace would be warned about,
   * i.e. trespassing it would not be possible.
   *
   * This returns false for airspaces that have been "acknowledged for
   * day" (see GetAckDay()) or airspaces that are inactive or
   * airspaces that are not configured for airspace warnings.
   */
  [[gnu::pure]]
  bool IsActive(const AbstractAirspace &airspace) const noexcept;

private:
  void ApplyNotamDayState(AirspaceWarning &warning) noexcept;

  /** Keep the most severe active warning at the front. */
  void Resort() noexcept;

  /**
   * Revoke every clearance, including those remembered for NOTAMs
   * by station.
   */
  void RevokeAllClearances() noexcept;

  /**
   * While the aircraft is inside a cleared airspace, silence a
   * surrounding airspace whose warning has no horizontal distance.
   * A boundary still ahead is the exit from the clearance and keeps
   * alerting, including a climb that reaches the top within the
   * warning time. Leaving the cleared airspace lets the outside
   * warning return.
   *
   * @return true if a warning was newly covered
   */
  bool CoverOutsideAirspaces() noexcept;

  /**
   * Ack Day on a surrounding airspace the aircraft is already
   * under. A boundary still ahead keeps alerting.
   *
   * @return true if a warning was newly acknowledged
   */
  bool AckOutsideAirspaces(const AbstractAirspace &acked) noexcept;

  void ApplyRememberedDayState(AirspaceWarning &warning) noexcept;

  /** Drop Ack Day addresses that are no longer in the database. */
  void DropAckDayForAbsentAirspaces() noexcept;

  AirspaceWarning *FindWarningByNotamDayAckKey(std::string_view key) noexcept;
  const AirspaceWarning *
  FindWarningByNotamDayAckKey(std::string_view key) const noexcept;

  bool UpdateTask(const AircraftState &state, const GlidePolar &glide_polar,
                  const TaskStats &task_stats);
  bool UpdateFilter(const AircraftState& state, const bool circling);
  bool UpdateGlide(const AircraftState& state, const GlidePolar &glide_polar);
  bool UpdateInside(const AircraftState& state, const GlidePolar &glide_polar);

  bool UpdatePredicted(const AircraftState& state,
                       const GeoPoint &location_predicted,
                       double altitude_predicted,
                       const AirspaceAircraftPerformance &perf,
                       const AirspaceWarning::State warning_state,
                       FloatDuration max_time) noexcept;

  /**
   * Check whether a warning interval is a thin corridor hugging a
   * cleared airspace: its entry point lies within @p tolerance of
   * the offending airspace's own boundary, and every sample along
   * the interval (entry, end of the warning-relevant part, and
   * steps of @p tolerance in between) is inside or within
   * @p tolerance of a cleared airspace whose vertical band contains
   * the current altitude.  Samples not genuinely inside the
   * offending airspace (exact geometry) are disregarded -- interval
   * endpoints from the integer projection can overshoot the real
   * boundary by up to a grid cell.  Such corridors are digitisation /
   * projection artifacts of near-coincident boundaries, not real
   * geometry; warnings on them are suppressed.
   */
  [[gnu::pure]]
  bool IsThinClearanceCorridor(const AirspaceWarningInterval &iv,
                               const AbstractAirspace &offending,
                               const AircraftState &state,
                               double tolerance) const noexcept;

  /**
   * Apply clearance suppression to the warning list.
   *
   * Two passes:
   * 1. For WARNING_INSIDE warnings of non-cleared airspaces,
   *    subtract the coverage of cleared airspaces the aircraft
   *    is physically inside from each warning interval, and drop
   *    residuals that are thin clearance corridors.
   *    Fully covered warnings keep WARNING_INSIDE state but
   *    are marked SetCoveredByClearance(true). Partially
   *    covered warnings with (time-to-arrival <= warning_time)
   *    become "near" warnings and set to the corresponding
   *    state
   * 2. For non-INSIDE warnings, subtract cleared intervals
   *    from approach intervals; suppress fully-covered
   *    warnings.
   */
  void ProcessClearanceIntervals(
      const AircraftState &state,
      const GlidePolar &glide_polar,
      bool circling,
      const TaskStats &task_stats) noexcept;
};
