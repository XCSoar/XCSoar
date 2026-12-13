// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Session/SessionState.hpp"
#include "LocalPath.hpp"
#include "Profile/Map.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "util/ScopeExit.hxx"
#include "util/StringAPI.hxx"

#include "TestUtil.hpp"

#include <stdio.h>

static bool
WriteRaw(Path path, const char *text) noexcept
{
  FILE *file = fopen(path.c_str(), "w");
  if (file == nullptr)
    return false;

  fputs(text, file);
  fclose(file);
  return true;
}

static void
TestRoundTrip()
{
  SessionState state;
  state.flying = true;
  state.have_ballast = true;
  state.ballast_litres = 120;
  state.have_crew = true;
  state.crew_mass = 95;
  state.have_bugs = true;
  state.bugs = 0.98;
  state.have_qnh = true;
  state.qnh_hpa = 1015;
  state.have_max_temp = true;
  state.max_temp_k = 300;
  state.have_atc_reference = true;
  state.atc_reference = GeoPoint(Angle::Degrees(8.5),
                                 Angle::Degrees(47.4));
  state.have_atc_declination = true;
  state.atc_declination_deg = -2;
  state.have_goto = true;
  state.goto_id = 42;
  state.have_goto_location = true;
  state.goto_location = GeoPoint(Angle::Degrees(8.51),
                                 Angle::Degrees(47.49));
  state.have_goto_elevation = true;
  state.goto_elevation = 450;
  state.goto_name = "(goto)";
  state.checklist_file = "checklists/xcsoar-checklist.txt";
  state.checklist_page = 1;
  state.checklist[0].present = true;
  state.checklist[0].sum = SessionHash("page");
  state.checklist[0].ticks = "1010";

  const Path path("output/TestSession.txt");
  SaveSession(state, path);

  SessionState loaded;
  LoadSession(loaded, path);

  ok1(loaded.flying);
  ok1(equals(loaded.ballast_litres, 120));
  ok1(equals(loaded.crew_mass, 95));
  ok1(equals(loaded.bugs, 0.98));
  ok1(loaded.have_qnh);
  ok1(equals(loaded.qnh_hpa, 1015));
  ok1(loaded.have_max_temp);
  ok1(equals(loaded.max_temp_k, 300));
  ok1(loaded.have_atc_reference);
  ok1(equals(loaded.atc_reference.longitude.Degrees(), 8.5));
  ok1(equals(loaded.atc_reference.latitude.Degrees(), 47.4));
  ok1(equals(loaded.atc_declination_deg, -2));
  ok1(loaded.ShouldRestoreGoto());
  ok1(loaded.goto_id == 42);
  ok1(loaded.goto_name == "(goto)");
  ok1(equals(loaded.goto_elevation, 450));
  ok1(loaded.checklist_page == 1);
  ok1(loaded.checklist_file == "checklists/xcsoar-checklist.txt");

  std::string ticks;
  ok1(loaded.ChecklistTicks(0, SessionHash("page"), ticks));
  ok1(ticks == "1010");
  ok1(!loaded.modified);
  ok1(!loaded.seen_flying);
}

static void
TestFlyingClearIgnoresPolar()
{
  ok1(WriteRaw(Path("output/TestSessionFlying.txt"),
               "Flying=\"0\"\n"
               "BallastLitres=\"120\"\n"
               "CrewMass=\"95\"\n"
               "Bugs=\"0.98\"\n"));

  SessionState loaded;
  LoadSession(loaded, Path("output/TestSessionFlying.txt"));
  ok1(!loaded.flying);
  ok1(loaded.have_ballast);
  ok1(equals(loaded.ballast_litres, 120));
}

static void
TestBadGeoPoint()
{
  ok1(WriteRaw(Path("output/TestSessionGeo.txt"),
               "AtcReference=\"999 10\"\n"));

  SessionState loaded;
  LoadSession(loaded, Path("output/TestSessionGeo.txt"));
  ok1(!loaded.have_atc_reference);
  ok1(!loaded.atc_reference.IsValid());
}

static void
TestChecklistMismatch()
{
  SessionState state;
  state.checklist[0].present = true;
  state.checklist[0].sum = SessionHash("one");
  state.checklist[0].ticks = "11";

  std::string ticks;
  ok1(!state.ChecklistTicks(0, SessionHash("two"), ticks));
  ok1(state.ChecklistTicks(0, SessionHash("one"), ticks));
  ok1(ticks == "11");
  ok1(SessionHash("a") == SessionHash("a"));
  ok1(SessionHash("a") != SessionHash("b"));
}

static void
TestTakeoffGoto()
{
  SessionState state;
  state.have_goto = true;
  state.have_goto_location = true;
  state.goto_location = GeoPoint(Angle::Degrees(1), Angle::Degrees(2));
  state.goto_name = "(takeoff)";
  ok1(!state.ShouldRestoreGoto());

  state.goto_name = "(goto)";
  ok1(state.ShouldRestoreGoto());
}

static void
TestFlyingLatch()
{
  SessionState state;
  state.flying = true;
  state.have_ballast = true;
  state.ballast_litres = 40;

  ok1(!state.NoteFlying(false, 0, 90, 1));
  ok1(state.flying);
  ok1(equals(state.ballast_litres, 40));

  ok1(state.NoteFlying(true, 10, 80, 0.9));
  ok1(state.seen_flying);
  ok1(state.flying);
  ok1(equals(state.ballast_litres, 10));
  ok1(equals(state.crew_mass, 80));
  ok1(equals(state.bugs, 0.9));

  ok1(state.NoteFlying(false, 10, 80, 0.9));
  ok1(!state.flying);
  ok1(!state.NoteFlying(false, 0, 90, 1));
}

static void
TestDeclinedRestore()
{
  SessionState state;
  state.restore_declined = true;

  ok1(!state.NoteFlying(true, 10, 80, 0.9));
  ok1(!state.flying);
  ok1(!state.seen_flying);

  ok1(!state.NoteFlying(false, 10, 80, 0.9));
  ok1(!state.restore_declined);

  ok1(state.NoteFlying(true, 10, 80, 0.9));
  ok1(state.flying);
}

static void
TestNonFinite()
{
  ok1(WriteRaw(Path("output/TestSessionNonFinite.txt"),
               "BallastLitres=\"inf\"\n"
               "CrewMass=\"nan\"\n"
               "AtcDeclination=\"nan\"\n"
               "GotoElevation=\"inf\"\n"
               "GotoId=\"7\"\n"));

  SessionState loaded;
  LoadSession(loaded, Path("output/TestSessionNonFinite.txt"));
  ok1(!loaded.have_ballast);
  ok1(!loaded.have_crew);
  ok1(!loaded.have_atc_declination);
  ok1(!loaded.have_goto_elevation);
  ok1(loaded.have_goto);
  ok1(loaded.goto_id == 7);
}

/**
 * The profile keys of the session file and the in-flight values share
 * one file; saving one must not lose the other.
 */
static void
TestSettings()
{
  SessionState state;
  state.flying = true;
  state.app_version = "7.48-test";
  state.checklist_file = "checklists/xcsoar-checklist.txt";

  ProfileMap settings;
  settings.Set("LastProfile", "profiles/club.prf");
  /* a profile key must not pose as an in-flight value */
  settings.Set("Flying", "0");
  settings.Set("ChecklistFile", "other.xcc");
  settings.Set("Checklist.0.Future", "1");
  settings.Set("Checklist.Flying", "1");
  settings.Set("Checklist.32.Ticks", "1");

  const Path path("output/TestSessionSettings.txt");
  SaveSession(state, path, &settings);

  SessionState loaded;
  ProfileMap loaded_settings;
  loaded_settings.Set("stale", "1");
  LoadSession(loaded, path, &loaded_settings);

  ok1(loaded.flying);
  ok1(loaded.app_version == "7.48-test");
  ok1(!loaded_settings.Exists("Version"));
  ok1(loaded.checklist_file == "checklists/xcsoar-checklist.txt");
  ok1(StringIsEqual(loaded_settings.Get("LastProfile", ""),
                    "profiles/club.prf"));
  ok1(!loaded_settings.Exists("Flying"));
  ok1(!loaded_settings.Exists("ChecklistFile"));
  ok1(StringIsEqual(loaded_settings.Get("Checklist.0.Future", ""), "1"));
  ok1(StringIsEqual(loaded_settings.Get("Checklist.Flying", ""), "1"));
  ok1(StringIsEqual(loaded_settings.Get("Checklist.32.Ticks", ""), "1"));
  ok1(!loaded_settings.Exists("stale"));
  ok1(!loaded_settings.IsModified());

  ok1(Session::IsNativeKey("GotoName"));
  ok1(Session::IsNativeKey("Checklist.3.Ticks"));
  ok1(Session::IsNativeKey("Checklist.12.Sum"));
  ok1(Session::IsNativeKey("Checklist.31.Ticks"));
  ok1(!Session::IsNativeKey("Checklist.00.Sum"));
  ok1(!Session::IsNativeKey("Checklist.x.Ticks"));
  ok1(!Session::IsNativeKey("Checklist.3.TicksMore"));
  ok1(Session::IsNativeKey("ChecklistPage"));
  ok1(!Session::IsNativeKey("LastProfile"));
  /* a newer version's setting is kept, not taken for one of these */
  ok1(!Session::IsNativeKey("GotoFuture"));
  ok1(!Session::IsNativeKey("ChecklistFuture"));
}

static void
TestFlightGlider()
{
  const Path ls8("planes/LS-8.xcp"), asg29("planes/ASG-29.xcp");
  const Path club("devices/club.xcd"), own("devices/own.xcd");

  const Path data_path("output/TestSessionData");
  Directory::Remove(data_path);
  Directory::CreateRecursive(data_path);
  SetSingleDataPath(data_path);
  AtScopeExit(data_path) { Directory::Remove(data_path); };

  SessionState state;
  state.have_flight_glider = true;
  state.flight_device = "devices/club.xcd";

  const Path path("output/TestSessionFlightGlider.txt");
  SaveSession(state, path);

  SessionState loaded;
  LoadSession(loaded, path);
  ok1(loaded.have_flight_glider);
  ok1(loaded.flight_plane.empty());

  ok1(loaded.IsFlightGlider(nullptr, club));
  ok1(!loaded.IsFlightGlider(ls8, club));
  /* the polar of both comes from the vario */
  ok1(!loaded.IsFlightGlider(nullptr, own));
  ok1(SessionState().IsFlightGlider(ls8, own));

  /* a plane activated in flight takes over the flight */
  auto &live = Session::State();
  live.flying = true;
  Session::NoteFlightGlider(ls8, club);
  Session::NoteFlightGlider(asg29, club);
  ok1(live.flying);
  ok1(live.IsFlightGlider(asg29, club));
  ok1(!live.IsFlightGlider(ls8, club));

  /* started with another glider: the file keeps the unfinished
     flight for a start with its own, until this one takes off */
  live = {};
  live.flying = true;
  Session::NoteFlightGlider(ls8, club);
  Session::NoteQNH(1013);
  Session::NoteMaxTemp(300);
  Session::KeepOtherGliderFlight();
  ok1(!live.flying);

  Session::NoteFlightGlider(asg29, own);
  Session::NoteQNH(990);
  Session::Flush();
  const auto file = LocalPath("xcsoar-session.txt");
  SessionState kept;
  LoadSession(kept, file);
  ok1(kept.flying);
  ok1(kept.IsFlightGlider(ls8, club));
  ok1(kept.qnh_hpa == 1013);

  ok1(live.NoteFlying(true, 0, 80, 1));
  Session::Flush();
  SessionState taken_off;
  LoadSession(taken_off, file);
  ok1(taken_off.IsFlightGlider(asg29, own));
  ok1(taken_off.qnh_hpa == 990);
  ok1(!taken_off.have_max_temp);

  /* a finished flight is not kept: this glider's values are saved */
  live = {};
  Session::NoteFlightGlider(ls8, club);
  Session::KeepOtherGliderFlight();
  Session::NoteFlightGlider(asg29, own);
  Session::NoteQNH(1020);
  Session::Flush();
  SessionState landed;
  LoadSession(landed, file);
  ok1(landed.IsFlightGlider(asg29, own));
  ok1(landed.qnh_hpa == 1020);

  /* the data directory moved, with the session file */
  live = {};
  Session::NoteFlightGlider(LocalPath("planes/LS-8.xcp"),
                            LocalPath("devices/club.xcd"));
  SessionState before_move;
  LoadSession(before_move, file);
  const auto moved = AllocatedPath::Build(data_path, "moved");
  SetSingleDataPath(moved);
  ok1(before_move.IsFlightGlider(LocalPath("planes/LS-8.xcp"),
                                 LocalPath("devices/club.xcd")));
  ok1(!before_move.IsFlightGlider(LocalPath("planes/ASG-29.xcp"),
                                  LocalPath("devices/club.xcd")));
  SetSingleDataPath(data_path);
}

static void
TestStartupMode()
{
  ProfileMap map;
  ok1(!Session::GetStartupMode(map));

  map.Set("StartupMode", "2");
  ok1(Session::GetStartupMode(map) == StartupMode::SIMULATOR);

  map.Set("StartupMode", "99");
  ok1(!Session::GetStartupMode(map));

  map.Set("StartupMode", "garbage");
  ok1(!Session::GetStartupMode(map));

  /* 257 truncates to FLY if stored in the enum's 8-bit type */
  map.Set("StartupMode", "257");
  ok1(!Session::GetStartupMode(map));
}

int
main()
{
  plan_tests(22 + 4 + 3 + 5 + 2 + 12 + 7 + 7 + 23 + 21 + 5);

  TestRoundTrip();
  TestFlyingClearIgnoresPolar();
  TestBadGeoPoint();
  TestChecklistMismatch();
  TestTakeoffGoto();
  TestFlyingLatch();
  TestDeclinedRestore();
  TestNonFinite();
  TestSettings();
  TestFlightGlider();
  TestStartupMode();

  return exit_status();
}
