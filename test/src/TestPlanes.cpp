// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Plane/Plane.hpp"
#include "Plane/PlaneFileGlue.hpp"
#include "Plane/PlaneGlue.hpp"
#include "Computer/Settings.hpp"
#include "Engine/GlideSolvers/GlidePolar.hpp"
#include "Polar/PolarGlue.hpp"
#include "io/FileLineReader.hpp"
#include "io/FileOutputStream.hxx"
#include "io/KeyValueFileReader.hpp"
#include "io/KeyValueFileWriter.hpp"
#include "Units/System.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "TestUtil.hpp"
#include "util/StringAPI.hxx"
#include "util/PrintException.hxx"
#include "util/SpanCast.hxx"

#include <stdlib.h>

/* PlaneGlue::FromProfile() reads a pre-6.7 polar; there is none here */
bool
PolarGlue::LoadFromProfile([[maybe_unused]] PolarInfo &polar) noexcept
{
  return false;
}
static void
TestReader()
{
  Plane plane;
  PlaneGlue::ReadFile(plane, Path("test/data/D-4449.xcp"));

  ok1(plane.registration == "D-4449");
  ok1(plane.competition_id == "TH");
  ok1(plane.type == "Hornet");
  ok1(plane.handicap == 100);
  ok1(plane.polar_name == "Hornet");
  ok1(equals(plane.polar_shape[0].v,
             Units::ToSysUnit(80, Unit::KILOMETER_PER_HOUR)));
  ok1(equals(plane.polar_shape[1].v,
             Units::ToSysUnit(120, Unit::KILOMETER_PER_HOUR)));
  ok1(equals(plane.polar_shape[2].v,
             Units::ToSysUnit(160, Unit::KILOMETER_PER_HOUR)));
  ok1(equals(plane.polar_shape[0].w, -0.606));
  ok1(equals(plane.polar_shape[1].w, -0.99));
  ok1(equals(plane.polar_shape[2].w, -1.918));
  ok1(equals(plane.polar_shape.reference_mass, 318));
  ok1(equals(plane.dry_mass_obsolete, 302));
  ok1(equals(plane.empty_mass, 212));
  ok1(equals(plane.max_ballast, 100));
  ok1(equals(plane.max_takeoff_mass, 0));
  ok1(plane.dump_time == 90);
  ok1(equals(plane.max_speed, 41.666));
  ok1(equals(plane.wing_area, 9.8));
  ok1(equals(plane.weglide_glider_type, 261));

  plane = Plane();
  PlaneGlue::ReadFile(plane, Path("test/data/D-4449dry.xcp"));
  ok1(equals(plane.empty_mass, 212));
}

static void
TestWriter()
{
  Plane plane;
  plane.registration = "D-4449";
  plane.competition_id = "TH";
  plane.type = "Hornet";
  plane.handicap = 100;
  plane.polar_name = "Hornet";
  plane.polar_shape[0].v = Units::ToSysUnit(80, Unit::KILOMETER_PER_HOUR);
  plane.polar_shape[1].v = Units::ToSysUnit(120, Unit::KILOMETER_PER_HOUR);
  plane.polar_shape[2].v = Units::ToSysUnit(160, Unit::KILOMETER_PER_HOUR);
  plane.polar_shape[0].w = -0.606;
  plane.polar_shape[1].w = -0.99;
  plane.polar_shape[2].w = -1.918;
  plane.polar_shape.reference_mass = 318;
  plane.dry_mass_obsolete = 302;
  plane.empty_mass = 212;
  plane.max_ballast = 100;
  plane.max_takeoff_mass = 550;
  plane.dump_time = 90;
  plane.max_speed = 41.666;
  plane.wing_area = 9.8;
  plane.weglide_glider_type = 160;

  PlaneGlue::WriteFile(plane, Path("output/D-4449.xcp"));

  FileLineReaderA reader(Path("output/D-4449.xcp"));

  unsigned count = 0;
  bool found1 = false, found2 = false, found3 = false, found4 = false;
  bool found5 = false, found6 = false, found7 = false, found8 = false;
  bool found9 = false, found10 = false, found11 = false, found12 = false;
  bool found13 = false, found14 = false, found15 = false;

  char *line;
  while ((line = reader.ReadLine()) != NULL) {
    if (StringIsEqual(line, "Registration=\"D-4449\""))
      found1 = true;
    if (StringIsEqual(line, "CompetitionID=\"TH\""))
      found2 = true;
    if (StringIsEqual(line, "Type=\"Hornet\""))
      found3 = true;
    if (StringIsEqual(line, "Handicap=\"100\""))
      found4 = true;
    if (StringIsEqual(line, "PolarName=\"Hornet\""))
      found5 = true;
    if (StringIsEqual(line, "PolarInformation=\"80.000,-0.606,120.000,-0.990,160.000,-1.918\""))
      found6 = true;
    if (StringIsEqual(line, "PolarReferenceMass=\"318.000000\""))
      found7 = true;
    if (StringIsEqual(line, "PlaneEmptyMass=\"212.000000\""))
      found8 = true;
    if (StringIsEqual(line, "MaxBallast=\"100.000000\""))
      found9 = true;
    if (StringIsEqual(line, "MaxTakeoffMass=\"550.000000\""))
      found15 = true;
    if (StringIsEqual(line, "DumpTime=\"90.000000\""))
      found10 = true;
    if (StringIsEqual(line, "MaxSpeed=\"41.666000\""))
      found11 = true;
    if (StringIsEqual(line, "WingArea=\"9.800000\""))
      found12 = true;
    if (StringIsEqual(line, "WeGlideAircraftType=\"160\""))
      found13 = true;
    if (StringIsEqual(line, "PolarDryMass=\"302.000000\""))
      found14 = true;

    count++;
  }

  ok1(count == 15);
  ok1(found1);
  ok1(found2);
  ok1(found3);
  ok1(found4);
  ok1(found5);
  ok1(found6);
  ok1(found7);
  ok1(found8);
  ok1(found9);
  ok1(found10);
  ok1(found11);
  ok1(found12);
  ok1(found13);
  ok1(found14);
  ok1(found15);
}

/**
 * A plane which cannot be read must not modify the current one.
 */
static void
TestReadFailure()
{
  Plane plane;
  ok1(PlaneGlue::ReadFile(plane, Path("test/data/D-4449.xcp")));
  const double empty_mass = plane.empty_mass;

  /* the polar is missing */
  const Path malformed("output/malformed.xcp");
  {
    FileOutputStream file(malformed);
    file.Write(AsBytes(std::string_view{"Registration=\"D-0000\"\n"
                                        "PlaneEmptyMass=\"1\"\n"}));
    file.Commit();
  }

  ok1(!PlaneGlue::ReadFile(plane, malformed));
  ok1(StringIsEqual(plane.registration, "D-4449"));
  ok1(plane.empty_mass == empty_mass);
  ok1(plane.plane_profile_active);
  File::Delete(malformed);

  ok1(!PlaneGlue::ReadFile(plane, malformed));
  ok1(StringIsEqual(plane.registration, "D-4449"));
  ok1(plane.plane_profile_active);
}

/**
 * An incomplete plane can be repaired with the values which are there.
 */
static void
TestReadPartialFile()
{
  /* the polar is missing */
  const Path path("output/partial.xcp");
  {
    FileOutputStream file(path);
    file.Write(AsBytes(std::string_view{"Registration=\"D-0000\"\n"
                                        "PlaneEmptyMass=\"250\"\n"}));
    file.Commit();
  }

  Plane plane;
  ok1(!PlaneGlue::ReadPartialFile(plane, path));
  ok1(StringIsEqual(plane.registration, "D-0000"));
  ok1(equals(plane.empty_mass, 250));
  ok1(plane.type.empty());
  ok1(plane.handicap == 100);
  ok1(equals(plane.polar_shape.reference_mass, 0));
  File::Delete(path);

  bool threw = false;
  try {
    PlaneGlue::ReadPartialFile(plane, path);
  } catch (...) {
    threw = true;
  }
  ok1(threw);

  ok1(PlaneGlue::ReadPartialFile(plane, Path("test/data/D-4449.xcp")));
}

static bool
HasRegistration(Path path, const char *registration)
{
  Plane plane;
  return PlaneGlue::ReadFile(plane, path) &&
    StringIsEqual(plane.registration, registration);
}

static void
TestRenameFile()
{
  const Path dir("output/test-rename-plane");
  Directory::Remove(dir);

  const auto old_path = AllocatedPath::Build(dir, "old.xcp");
  const auto new_path = AllocatedPath::Build(dir, "new.xcp");
  const auto sub_path = AllocatedPath::Build(dir, "D/1234.xcp");
  const auto blocked_path = AllocatedPath::Build(dir, "new.xcp/1234.xcp");

  Plane plane;
  ok1(PlaneGlue::ReadFile(plane, Path("test/data/D-4449.xcp")));
  plane.registration = "existing";
  PlaneGlue::WriteFile(plane, new_path);
  plane.registration = "renamed";
  PlaneGlue::WriteFile(plane, old_path);

  /* replaces an existing file */
  PlaneGlue::RenameFile(old_path, new_path);
  ok1(!File::Exists(old_path));
  ok1(HasRegistration(new_path, "renamed"));

  /* creates the missing directory */
  PlaneGlue::WriteFile(plane, old_path);
  PlaneGlue::RenameFile(old_path, sub_path);
  ok1(!File::Exists(old_path));
  ok1(HasRegistration(sub_path, "renamed"));

  /* fails because "new.xcp" is not a directory */
  PlaneGlue::WriteFile(plane, old_path);
  bool threw = false;
  try {
    PlaneGlue::RenameFile(old_path, blocked_path);
  } catch (...) {
    threw = true;
  }
  ok1(threw);
  ok1(HasRegistration(old_path, "renamed"));

  Directory::Remove(dir);
}

static void
TestOverMaxTakeoffMass()
{
  Plane plane;
  plane.max_takeoff_mass = 0;
  ok1(!plane.IsOverMaxTakeoffMass(600));

  plane.max_takeoff_mass = 550;
  ok1(!plane.IsOverMaxTakeoffMass(550));
  ok1(!plane.IsOverMaxTakeoffMass(549));
  ok1(plane.IsOverMaxTakeoffMass(550.1));
}

static void
TestSynchronize()
{
  ComputerSettings settings{};
  GlidePolar gp = GlidePolar::Invalid();

  Plane plane;
  PlaneGlue::ReadFile(plane, Path("test/data/D-4449.xcp"));
  ok1(PlaneGlue::Synchronize(plane, settings, gp));
  ok1(gp.IsValid());

  /* positive sink rates, as some development builds wrote them, do
     not give a polar; the previous plane's must not stay in place */
  for (unsigned i = 0; i < 3; ++i)
    plane.polar_shape[i].w = -plane.polar_shape[i].w;
  ok1(!PlaneGlue::Synchronize(plane, settings, gp));
  ok1(!gp.IsValid());

  /* valid coefficients, but no mass at all */
  for (unsigned i = 0; i < 3; ++i)
    plane.polar_shape[i].w = -plane.polar_shape[i].w;
  plane.empty_mass = 0;
  gp.SetCrewMass(0, false);
  ok1(!PlaneGlue::Synchronize(plane, settings, gp));
  ok1(!gp.IsValid());

  /* ballast left from the previous plane does not stand in for the
     dry mass */
  gp.SetBallastLitres(50);
  ok1(!PlaneGlue::Synchronize(plane, settings, gp));
  ok1(!gp.IsValid());

  /* no plane polar at all: wait for one from a device */
  plane.polar_shape.reference_mass = 0;
  ok1(PlaneGlue::Synchronize(plane, settings, gp));
  ok1(!gp.IsValid());
}

int main()
try {
  plan_tests(74);

  TestReader();
  TestReadFailure();
  TestReadPartialFile();
  TestSynchronize();
  TestOverMaxTakeoffMass();
  TestWriter();
  TestRenameFile();

  return exit_status();
} catch (...) {
  PrintException(std::current_exception());
  return EXIT_FAILURE;
}
