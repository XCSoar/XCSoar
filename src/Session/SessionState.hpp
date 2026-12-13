// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Geo/GeoPoint.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

class Path;
class ProfileMap;

/**
 * Which mode XCSoar starts in; ASK shows the fly/simulator prompt.
 * Ignored when "-fly" or "-simulator" was passed on the command line.
 */
enum class StartupMode : uint_least8_t {
  ASK,
  FLY,
  SIMULATOR,
  COUNT
};

/** Pages kept in the session file. Matches the checklist dialog. */
static constexpr unsigned SESSION_MAX_CHECKLIST_PAGES = 32;

/**
 * One checklist page in #SessionState.  @c sum is FNV-1a of the page
 * text.  @c ticks is @c 0 and @c 1 in checkbox order.
 */
struct SessionChecklistPage {
  bool present = false;
  uint32_t sum = 0;
  std::string ticks;

  bool operator==(const SessionChecklistPage &) const noexcept = default;
};

/**
 * A page handed to Session::NoteChecklist().
 * Views stay valid for the call.
 */
struct SessionChecklistNote {
  uint32_t sum = 0;
  std::string_view ticks;
};

/**
 * Flight state that must not live in a shareable @c .prf.
 * Restored on startup only when @c flying is set.
 */
struct SessionState {
  bool modified = false;

  /** Set after this process has seen @c flying true.  Not stored. */
  bool seen_flying = false;

  /**
   * Set when the pilot declines restore.  Not stored.
   * Cleared once this process sees the aircraft on the ground, so
   * the next takeoff can be recorded.
   */
  bool restore_declined = false;

  /**
   * Set when this start flies another glider than the flight in the
   * file: that flight is written in place of this state until this
   * one takes off, so a start with its glider can still restore it.
   * Not stored.  See Session::KeepOtherGliderFlight().
   */
  bool other_glider = false;

  bool flying = false;

  /**
   * The XCSoar version that wrote the file.  Empty for a file from
   * before 7.48.
   */
  std::string app_version;

  /**
   * The plane and device file used last in Fly mode, empty for none:
   * the glider that the ballast and crew of an unfinished flight
   * belong to.
   */
  bool have_flight_glider = false;
  std::string flight_plane, flight_device;

  bool have_ballast = false;
  bool have_crew = false;
  bool have_bugs = false;
  double ballast_litres = 0;
  double crew_mass = 0;
  double bugs = 1;

  /** QNH in hPa. */
  bool have_qnh = false;
  double qnh_hpa = 0;

  /** Forecast maximum temperature in Kelvin. */
  bool have_max_temp = false;
  double max_temp_k = 0;

  bool have_atc_reference = false;
  GeoPoint atc_reference = GeoPoint::Invalid();
  bool have_atc_declination = false;
  double atc_declination_deg = 0;

  bool have_goto = false;
  unsigned goto_id = 0;
  bool have_goto_location = false;
  GeoPoint goto_location = GeoPoint::Invalid();
  bool have_goto_elevation = false;
  double goto_elevation = 0;
  std::string goto_name;

  std::string checklist_file;
  unsigned checklist_page = 0;
  std::array<SessionChecklistPage, SESSION_MAX_CHECKLIST_PAGES> checklist{};

  [[nodiscard]] bool ShouldRestoreGoto() const noexcept;

  /**
   * Copy ticks for @p page when the text hash matches.
   * @return false when the page is absent or the text changed
   */
  [[nodiscard]] bool ChecklistTicks(unsigned page, uint32_t sum,
                                    std::string &ticks) const noexcept;

  /**
   * Can an unfinished flight have been flown with this plane and
   * device file?
   */
  [[nodiscard]] bool IsFlightGlider(Path plane,
                                    Path device) const noexcept;

  /**
   * @return true when the persisted flying flag or polar snapshot changed
   */
  bool NoteFlying(bool now_flying, double ballast_litres, double crew_mass,
                  double bugs) noexcept;
};

[[nodiscard]] uint32_t
SessionHash(std::string_view text) noexcept;

/**
 * Replace @p state with the file.  Throws on I/O error.
 * A missing key leaves that field at its default.
 *
 * @param settings if not nullptr, receives every key of the file
 * that is not one of the in-flight values
 */
void
LoadSession(SessionState &state, Path path, ProfileMap *settings=nullptr);

/**
 * Throws on I/O error.  Does not clear @c modified.
 *
 * @param settings if not nullptr, written to the file along with the
 * in-flight values
 */
void
SaveSession(const SessionState &state, Path path,
            const ProfileMap *settings=nullptr);

namespace Session {

SessionState &
State() noexcept;

/**
 * The profile keys kept in the session file (#Profile::Store::SESSION),
 * e.g. the last used profile.  Flush() writes them when modified.
 */
ProfileMap &
Settings() noexcept;

/**
 * Is this one of the in-flight value names of the session file?
 * Those are not profile keys, even where the name is the same
 * ("ChecklistFile").
 */
[[gnu::pure]]
bool
IsNativeKey(std::string_view key) noexcept;

/** Load @c xcsoar-session.txt.  A missing file resets to defaults. */
void
Load() noexcept;

/** Write the file when the state or the settings were modified. */
void
Flush() noexcept;

/**
 * The file was replaced behind our back (a backup was restored): do
 * not write it again, so that the next start reads the new one.
 */
void
StopSaving() noexcept;

/** A restore has replaced nothing after all: undo StopSaving(). */
void
ResumeSaving() noexcept;

/** ProcessTimer may call this after startup has applied the file. */
[[nodiscard]] bool
IsReady() noexcept;

void
SetReady() noexcept;

/**
 * Record the running XCSoar version.  The next Flush() writes the
 * file if another version wrote it last.
 */
void
NoteAppVersion(std::string_view version) noexcept;

/** Forget the in-flight snapshot.  The next start will not ask. */
void
DeclineRestore() noexcept;

/**
 * The startup mode stored in @p map, the session file's settings or
 * a file from before they moved there.  std::nullopt if it has none
 * or a value that does not fit the enum.
 */
[[gnu::pure]]
std::optional<StartupMode>
GetStartupMode(const ProfileMap &map) noexcept;

/**
 * This start flies another glider than the unfinished flight in the
 * file: start with an empty state, and keep that flight in the file
 * as loaded until this one takes off.
 */
void
KeepOtherGliderFlight() noexcept;

/**
 * Record the plane and device file in use in Fly mode.  Writes the
 * file when they change.
 */
void
NoteFlightGlider(Path plane, Path device) noexcept;

/** Record the live polar.  Does not write the file. */
void
NotePolar(double ballast_litres, double crew_mass, double bugs) noexcept;

/** Record QNH in hPa.  Writes the file when the value changes. */
void
NoteQNH(double hpa) noexcept;

/** Record the forecast maximum temperature in Kelvin. */
void
NoteMaxTemp(double kelvin) noexcept;

void
NoteAtcReference(const GeoPoint &reference) noexcept;

void
ClearAtcReference() noexcept;

void
NoteAtcDeclination(double degrees) noexcept;

void
NoteGoto(unsigned id, const GeoPoint &location, bool has_elevation,
         double elevation, std::string_view name) noexcept;

void
ClearGoto() noexcept;

void
NoteChecklist(std::string_view path, unsigned page,
              std::span<const SessionChecklistNote> pages) noexcept;

void
ClearChecklist() noexcept;

}
