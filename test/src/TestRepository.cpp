// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Repository/Parser.hpp"
#include "Repository/FileRepository.hpp"
#include "Repository/Glue.hpp"
#include "io/LineReader.hpp"
#include "TestUtil.hpp"

#include <cstring>

/**
 * A simple in-memory NLineReader for testing.
 * Splits input on newlines, returning writable lines.
 */
class StringLineReader : public NLineReader {
  char *p;

public:
  explicit StringLineReader(char *buffer) noexcept
    :p(buffer) {}

  char *ReadLine() override {
    if (p == nullptr || *p == '\0')
      return nullptr;

    char *line = p;
    char *nl = strchr(p, '\n');
    if (nl != nullptr) {
      *nl = '\0';
      p = nl + 1;
    } else {
      p = nullptr;
    }
    return line;
  }
};

static void
TestEmpty()
{
  char input[] = "";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));
  ok1(repo.FindByName("anything") == nullptr);
}

static void
TestCommentsAndBlanks()
{
  char input[] =
    "# This is a comment\n"
    "\n"
    "  # indented comment\n"
    "  \n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));
  ok1(repo.FindByName("anything") == nullptr);
}

static void
TestSingleFile()
{
  char input[] =
    "name = test.xcw\n"
    "uri = http://example.com/test.xcw\n"
    "description = Test waypoints\n"
    "area = EU\n"
    "type = waypoint\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  const auto *f = repo.FindByName("test.xcw");
  ok1(f != nullptr);
  ok1(f->name == "test.xcw");
  ok1(f->uri == "http://example.com/test.xcw");
  ok1(f->description == "Test waypoints");
  ok(strcmp(f->GetArea(), "EU") == 0,
     "area matches");
  ok1(f->type == FileType::WAYPOINT);
  ok1(!f->HasHash());
}

static void
TestMultipleFiles()
{
  char input[] =
    "name = airspace.txt\n"
    "uri = http://example.com/airspace.txt\n"
    "type = airspace\n"
    "\n"
    "name = map.xcm\n"
    "uri = http://example.com/map.xcm\n"
    "type = map\n"
    "\n"
    "name = flarm.fln\n"
    "uri = http://example.com/flarm.fln\n"
    "type = flarmnet\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  const auto *a = repo.FindByName("airspace.txt");
  ok1(a != nullptr);
  ok1(a->type == FileType::AIRSPACE);

  const auto *m = repo.FindByName("map.xcm");
  ok1(m != nullptr);
  ok1(m->type == FileType::MAP);

  const auto *f = repo.FindByName("flarm.fln");
  ok1(f != nullptr);
  ok1(f->type == FileType::FLARMNET);
}

static void
TestAllTypes()
{
  char input[] =
    "name = a.sua\n"
    "uri = http://x/a\n"
    "type = airspace\n"
    "\n"
    "name = b.cup\n"
    "uri = http://x/b\n"
    "type = waypoint\n"
    "\n"
    "name = c.txt\n"
    "uri = http://x/c\n"
    "type = waypoint-details\n"
    "\n"
    "name = d.xcm\n"
    "uri = http://x/d\n"
    "type = map\n"
    "\n"
    "name = e.fln\n"
    "uri = http://x/e\n"
    "type = flarmnet\n"
    "\n"
    "name = f.rasp\n"
    "uri = http://x/f\n"
    "type = rasp\n"
    "\n"
    "name = g.xci\n"
    "uri = http://x/g\n"
    "type = xci\n"
    "\n"
    "name = h.tsk\n"
    "uri = http://x/h\n"
    "type = task\n"
    "\n"
    "name = i.xcl\n"
    "uri = http://x/i\n"
    "type = checklist\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  ok1(repo.FindByName("a.sua")->type == FileType::AIRSPACE);
  ok1(repo.FindByName("b.cup")->type == FileType::WAYPOINT);
  ok1(repo.FindByName("c.txt")->type == FileType::WAYPOINTDETAILS);
  ok1(repo.FindByName("d.xcm")->type == FileType::MAP);
  ok1(repo.FindByName("e.fln")->type == FileType::FLARMNET);
  ok1(repo.FindByName("f.rasp")->type == FileType::RASP);
  ok1(repo.FindByName("g.xci")->type == FileType::XCI);
  ok1(repo.FindByName("h.tsk")->type == FileType::TASK);
  ok1(repo.FindByName("i.xcl")->type == FileType::CHECKLIST);
}

static void
TestUnknownType()
{
  char input[] =
    "name = test.dat\n"
    "uri = http://x/test.dat\n"
    "type = bogus\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  const auto *f = repo.FindByName("test.dat");
  ok1(f != nullptr);
  ok1(f->type == FileType::UNKNOWN);
}

static void
TestUpdateDate()
{
  char input[] =
    "name = test.xcw\n"
    "uri = http://x/test.xcw\n"
    "update = 2024-06-15\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  const auto *f = repo.FindByName("test.xcw");
  ok1(f != nullptr);
  ok1(f->update_date.IsPlausible());
  ok1(f->update_date.year == 2024);
  ok1(f->update_date.month == 6);
  ok1(f->update_date.day == 15);
}

static void
TestInvalidDate()
{
  char input[] =
    "name = test.xcw\n"
    "uri = http://x/test.xcw\n"
    "update = not-a-date\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  const auto *f = repo.FindByName("test.xcw");
  ok1(f != nullptr);
  /* invalid date format leaves default invalid date */
  ok1(!f->update_date.IsPlausible());
}

static void
TestSha256()
{
  char input[] =
    "name = test.xcw\n"
    "uri = http://x/test.xcw\n"
    "sha256 = "
    "abcdef0123456789abcdef0123456789"
    "abcdef0123456789abcdef0123456789\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  const auto *f = repo.FindByName("test.xcw");
  ok1(f != nullptr);
  ok1(f->HasHash());
  ok1(f->sha256_hash[0] == std::byte{0xab});
  ok1(f->sha256_hash[1] == std::byte{0xcd});
  ok1(f->sha256_hash[2] == std::byte{0xef});
}

static void
TestInvalidSha256()
{
  char input[] =
    "name = test.xcw\n"
    "uri = http://x/test.xcw\n"
    "sha256 = tooshort\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  const auto *f = repo.FindByName("test.xcw");
  ok1(f != nullptr);
  /* invalid hash stays zeroed */
  ok1(!f->HasHash());
}

static void
TestMissingUri()
{
  /* a file with name but no uri is not valid and should be rejected */
  char input[] =
    "name = test.xcw\n"
    "description = No URI\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(!ParseFileRepository(repo, reader));
}

static void
TestMalformedLine()
{
  /* a line without '=' is malformed and should cause parse failure */
  char input[] =
    "name = test.xcw\n"
    "this line has no equals sign\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(!ParseFileRepository(repo, reader));
}

static void
TestInvalidFilename()
{
  /* filenames with path separators should be rejected */
  char input[] =
    "name = ../etc/passwd\n"
    "uri = http://x/evil\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(!ParseFileRepository(repo, reader));
}

static void
TestInvalidFilenameSlash()
{
  char input[] =
    "name = sub/file.xcw\n"
    "uri = http://x/sub/file.xcw\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(!ParseFileRepository(repo, reader));
}

static void
TestWhitespaceHandling()
{
  /* parser should strip whitespace around name and value */
  char input[] =
    "  name  =  spaced.xcw  \n"
    "  uri  =  http://x/spaced.xcw  \n"
    "  area  =  US  \n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  const auto *f = repo.FindByName("spaced.xcw");
  ok1(f != nullptr);
  ok1(f->uri == "http://x/spaced.xcw");
  ok(strcmp(f->GetArea(), "US") == 0,
     "area whitespace stripped");
}

static void
TestFindByName()
{
  char input[] =
    "name = first.xcw\n"
    "uri = http://x/first\n"
    "\n"
    "name = second.xcm\n"
    "uri = http://x/second\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  ok1(repo.FindByName("first.xcw") != nullptr);
  ok1(repo.FindByName("second.xcm") != nullptr);
  ok1(repo.FindByName("nonexistent") == nullptr);
  ok1(repo.FindByName("FIRST.XCW") == nullptr);
}

static void
TestFieldsBeforeName()
{
  /* fields appearing before any name= should be ignored */
  char input[] =
    "uri = http://x/orphan\n"
    "type = airspace\n"
    "\n"
    "name = real.xcw\n"
    "uri = http://x/real.xcw\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  ok1(repo.FindByName("real.xcw") != nullptr);
  /* the orphan uri should not create a file */
  unsigned count = 0;
  for ([[maybe_unused]] const auto &f : repo)
    ++count;
  ok1(count == 1);
}

static void
TestRaspForecastOutOfDate()
{
  const BrokenDate today(2026, 9, 21);
  const BrokenDate yesterday(2026, 9, 20);
  const BrokenDate frozen(2023, 1, 1);
  const BrokenDate tomorrow(2026, 9, 22);

  /* implausible mtime (including a missing/failed stat) is stale */
  ok1(IsRaspForecastOutOfDate(BrokenDate::Invalid(), today, frozen));

  /* first-download mtime that a replace can leave behind */
  ok1(IsRaspForecastOutOfDate(yesterday, today, frozen));
  ok1(IsRaspForecastOutOfDate(frozen, today, frozen));

  /* written today: frozen repository update= must not fetch again */
  ok1(!IsRaspForecastOutOfDate(today, today, frozen));
  ok1(!IsRaspForecastOutOfDate(today, today, yesterday));
  ok1(!IsRaspForecastOutOfDate(today, today, BrokenDate::Invalid()));

  /* repository advertised a newer publication date */
  ok1(IsRaspForecastOutOfDate(today, today, tomorrow));
}

static void
TestAvailableFile()
{
  AvailableFile f;
  f.Clear();

  ok1(f.IsEmpty());
  ok1(!f.IsValid());
  ok1(!f.HasHash());

  f.name = "test.xcw";
  ok1(!f.IsEmpty());
  ok1(!f.IsValid()); /* still no uri */

  f.uri = "http://x/test.xcw";
  ok1(f.IsValid());

  f.sha256_hash[15] = std::byte{0x42};
  ok1(f.HasHash());

  f.Clear();
  ok1(f.IsEmpty());
  ok1(!f.HasHash());
  ok1(f.type == FileType::UNKNOWN);
}

static void
TestSoftwareRecords()
{
  char input[] =
    "name = xcsoar-UNIX\n"
    "target = UNIX\n"
    "uri = https://download.xcsoar.org/releases/7.50/\n"
    "type = software-update\n"
    "version = 7.50\n"
    "channel = stable\n"
    "\n"
    "name = map.xcm\n"
    "uri = http://x/map.xcm\n"
    "type = map\n"
    "\n"
    "name = xcsoar-KOBO\n"
    "uri = https://x/kobo\n"
    "type = software-update\n"
    "target = KOBO\n"
    "version = 7.51-rc1\n"
    "channel = stable\n"
    "\n"
    "name = xcsoar-ANDROID\n"
    "uri = https://x/android\n"
    "type = software-update\n"
    "target = ANDROID\n"
    "version = 7.51\n"
    "channel = testing\n"
    "\n"
    "name = xcsoar-WIN64OPENGL\n"
    "uri = file:///etc/passwd\n"
    "type = software-update\n"
    "target = WIN64OPENGL\n"
    "version = 7.51\n"
    "channel = stable\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  /* software entries never reach the File Manager's list */
  ok1(repo.FindByName("xcsoar-UNIX") == nullptr);
  ok1(repo.FindByName("map.xcm") != nullptr);

  /* malformed version, non-stable channel and non-HTTP link are
     skipped */
  ok1(repo.software.size() == 1);
  ok1(repo.software.front().target == "UNIX");
  ok1(repo.software.front().version == VersionNumber(7, 50));
  ok1(repo.software.front().uri ==
      "https://download.xcsoar.org/releases/7.50/");
}

static void
TestFindSoftwareUpdate()
{
  FileRepository repo;
  repo.software.push_back({"UNIX", VersionNumber(7, 50), "https://x/750"});
  repo.software.push_back({"UNIX", VersionNumber(7, 51), "https://x/751"});
  repo.software.push_back({"KOBO", VersionNumber(7, 60), "https://x/kobo"});

  const auto *update =
    repo.FindSoftwareUpdate("UNIX", "x86_64", VersionNumber(7, 44));
  ok1(update != nullptr && update->version == VersionNumber(7, 51));

  /* the running version itself is not an update */
  ok1(repo.FindSoftwareUpdate("UNIX", "x86_64", VersionNumber(7, 51)) ==
      nullptr);

  /* another target's release is never offered */
  ok1(repo.FindSoftwareUpdate("WIN64", "x86_64", VersionNumber(7, 44)) ==
      nullptr);

  /* the same version from a user repository does not replace the
     main repository's entry */
  repo.software.push_back({"UNIX", VersionNumber(7, 51), "http://y/751",
                           "http://y/repository"});
  update = repo.FindSoftwareUpdate("UNIX", "x86_64", VersionNumber(7, 44));
  ok1(update != nullptr && update->source.empty());

  /* a package for another CPU is never offered */
  SoftwareRecord arm{"UNIX", VersionNumber(7, 60), "https://x/760"};
  arm.architecture = "aarch64";
  repo.software.push_back(std::move(arm));
  update = repo.FindSoftwareUpdate("UNIX", "x86_64", VersionNumber(7, 44));
  ok1(update != nullptr && update->version == VersionNumber(7, 51));
  update = repo.FindSoftwareUpdate("UNIX", "aarch64", VersionNumber(7, 44));
  ok1(update != nullptr && update->version == VersionNumber(7, 60));
}

static void
TestSoftwarePackage()
{
  char input[] =
    "name = xcsoar-UNIX-x86_64\n"
    "uri = https://xcsoar.org/download/\n"
    "type = software-update\n"
    "target = UNIX\n"
    "architecture = x86_64\n"
    "version = 7.50\n"
    "channel = stable\n"
    "package = https://x/XCSoar-7.50-x86_64.AppImage\n"
    "package-size = 1234\n"
    "sha256 = 00112233445566778899aabbccddeeff"
    "00112233445566778899aabbccddeeff\n"
    "\n"
    "name = xcsoar-UNIX-aarch64\n"
    "uri = https://xcsoar.org/download/\n"
    "type = software-update\n"
    "target = UNIX\n"
    "architecture = aarch64\n"
    "version = 7.50\n"
    "channel = stable\n"
    "package = https://x/XCSoar-7.50-aarch64.AppImage\n"
    "package-size = 999999999999\n"
    "sha256 = 00112233445566778899aabbccddeeff"
    "00112233445566778899aabbccddeeff\n"
    "\n"
    "name = xcsoar-KOBO\n"
    "uri = https://xcsoar.org/download/\n"
    "type = software-update\n"
    "target = KOBO\n"
    "version = 7.50\n"
    "channel = stable\n"
    "package = https://x/KoboRoot.tgz\n"
    "package-size = 1234\n"
    "sha256 = 0011\n";
  StringLineReader reader(input);
  FileRepository repo;

  ok1(ParseFileRepository(repo, reader));

  /* oversized and malformed hash: the whole entry is skipped */
  ok1(repo.software.size() == 1);

  const auto &record = repo.software.front();
  ok1(record.architecture == "x86_64");
  ok1(record.package &&
      record.package->uri == "https://x/XCSoar-7.50-x86_64.AppImage" &&
      record.package->size == 1234 &&
      record.package->sha256[1] == std::byte{0x11});
}

int main()
{
  plan_tests(
    2 +   // TestEmpty
    2 +   // TestCommentsAndBlanks
    8 +   // TestSingleFile
    7 +   // TestMultipleFiles
    10 +  // TestAllTypes
    3 +   // TestUnknownType
    6 +   // TestUpdateDate
    3 +   // TestInvalidDate
    6 +   // TestSha256
    3 +   // TestInvalidSha256
    1 +   // TestMissingUri
    1 +   // TestMalformedLine
    1 +   // TestInvalidFilename
    1 +   // TestInvalidFilenameSlash
    4 +   // TestWhitespaceHandling
    5 +   // TestFindByName
    3 +   // TestFieldsBeforeName
    7 +   // TestRaspForecastOutOfDate
    10 +  // TestAvailableFile
    7 +   // TestSoftwareRecords
    6 +   // TestFindSoftwareUpdate
    4     // TestSoftwarePackage
  );

  TestEmpty();
  TestCommentsAndBlanks();
  TestSingleFile();
  TestMultipleFiles();
  TestAllTypes();
  TestUnknownType();
  TestUpdateDate();
  TestInvalidDate();
  TestSha256();
  TestInvalidSha256();
  TestMissingUri();
  TestMalformedLine();
  TestInvalidFilename();
  TestInvalidFilenameSlash();
  TestWhitespaceHandling();
  TestSoftwareRecords();
  TestFindSoftwareUpdate();
  TestSoftwarePackage();
  TestFindByName();
  TestFieldsBeforeName();
  TestRaspForecastOutOfDate();
  TestAvailableFile();

  return exit_status();
}
