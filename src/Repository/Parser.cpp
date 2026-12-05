// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Parser.hpp"
#include "FileRepository.hpp"
#include "io/LineReader.hpp"
#include "util/StringStrip.hxx"
#include "util/StringCompare.hxx"
#include "util/HexString.hpp"
#include "util/NumberParser.hxx"
#include "system/Path.hpp"

#include <optional>
#include <stdexcept>

/**
 * Parses a line of the repository file.
 * Each line is of the form `name = value`
 * @returns A pointer to the value field.
 */
static const char *
ParseLine(char *line)
{
  char *separator = strchr(line, '=');
  if (separator == nullptr)
    /* malformed line */
    return nullptr;

  char *p = StripRight(line, separator);
  if (p == line)
    /* empty name */
    return nullptr;

  *p = 0;

  char *value = const_cast<char *>(StripLeft(separator + 1));
  StripRight(value);
  return value;
}

/**
 * The fields of a "type = software-update" entry; they may appear
 * before or after the "type" line.
 */
struct SoftwareFields {
  bool is_software = false;
  std::string target, version, channel, architecture;
  std::string package, package_size, sha256;
};

[[gnu::pure]]
static bool
IsHttpUri(const std::string &uri) noexcept
{
  return StringStartsWith(uri.c_str(), "https://") ||
    StringStartsWith(uri.c_str(), "http://");
}

/**
 * @return the package, or std::nullopt if a package field is missing
 * or malformed
 */
static std::optional<SoftwarePackage>
ParseSoftwarePackage(const SoftwareFields &fields) noexcept
{
  if (!IsHttpUri(fields.package))
    return std::nullopt;

  const auto size = ParseInteger<uint_least64_t>(fields.package_size);
  if (!size || *size == 0 || *size > MAX_SOFTWARE_PACKAGE_SIZE)
    return std::nullopt;

  try {
    return SoftwarePackage{
      fields.package, *size, ParseHexString<32>(fields.sha256),
    };
  } catch (const std::invalid_argument &) {
    return std::nullopt;
  }
}

/**
 * Add a software entry to the repository's software list.  An entry
 * this version does not understand (another channel, a malformed
 * version) is skipped, not an error: the index stays usable for the
 * File Manager.
 */
static void
CommitSoftware(FileRepository &repository, const AvailableFile &file,
               const SoftwareFields &fields)
{
  const auto version = VersionNumber::Parse(fields.version);
  if (!version || fields.target.empty() || fields.channel != "stable")
    return;

  /* the link is opened in the web browser: never another scheme, such
     as file: or one which launches an application */
  if (!IsHttpUri(file.uri))
    return;

  SoftwareRecord record{fields.target, *version, file.uri};
  record.architecture = fields.architecture;

  if (!fields.package.empty()) {
    /* a broken package description makes the whole entry suspect */
    record.package = ParseSoftwarePackage(fields);
    if (!record.package)
      return;
  }

  repository.software.push_back(std::move(record));
}

static bool
Commit(FileRepository &repository, AvailableFile &file,
       SoftwareFields &software)
{
  if (file.IsEmpty())
    return true;

  const Path path(file.name.c_str());
  if (!path.IsValidFilename())
    return false;

  if (!file.IsValid())
    return false;

  if (software.is_software)
    CommitSoftware(repository, file, software);
  else
    repository.files.emplace_back(std::move(file));

  file.Clear();
  software = {};
  return true;
}

bool
ParseFileRepository(FileRepository &repository, NLineReader &reader)
{
  AvailableFile file;
  file.Clear();
  SoftwareFields software;

  char *line;
  while ((line = reader.ReadLine()) != nullptr) {
    line = const_cast<char *>(StripLeft(line));
    if (*line == 0 || *line == '#')
      continue;

    const char *name = line, *value = ParseLine(line);
    if (value == nullptr)
      return false;

    if (StringIsEqual(name, "name")) {
      if (!Commit(repository, file, software))
        return false;

      file.name.assign(value);
    } else if (file.IsEmpty()) {
      /* ignore */
    } else if (StringIsEqual(name, "uri")) {
      file.uri.assign(value);
    } else if (StringIsEqual(name, "description")) {
      file.description.assign(value);
    } else if (StringIsEqual(name, "area")) {
      file.area = value;
    } else if (StringIsEqual(name, "type")) {
      if (StringIsEqual(value, "airspace"))
        file.type = FileType::AIRSPACE;
      else if (StringIsEqual(value, "waypoint-details"))
        file.type = FileType::WAYPOINTDETAILS;
      else if (StringIsEqual(value, "waypoint"))
        file.type = FileType::WAYPOINT;
      else if (StringIsEqual(value, "map"))
        file.type = FileType::MAP;
      else if (StringIsEqual(value, "flarmnet"))
        file.type = FileType::FLARMNET;
      else if (StringIsEqual(value, "rasp"))
        file.type = FileType::RASP;
      else if (StringIsEqual(value, "xci"))
        file.type = FileType::XCI;
      else if (StringIsEqual(value, "task"))
        file.type = FileType::TASK;
      else if (StringIsEqual(value, "checklist"))
        file.type = FileType::CHECKLIST;
      else if (StringIsEqual(value, "software-update"))
        software.is_software = true;
    } else if (StringIsEqual(name, "target")) {
      software.target.assign(value);
    } else if (StringIsEqual(name, "version")) {
      software.version.assign(value);
    } else if (StringIsEqual(name, "channel")) {
      software.channel.assign(value);
    } else if (StringIsEqual(name, "architecture")) {
      software.architecture.assign(value);
    } else if (StringIsEqual(name, "package")) {
      software.package.assign(value);
    } else if (StringIsEqual(name, "package-size")) {
      software.package_size.assign(value);
    } else if (StringIsEqual(name, "update")) {
      unsigned year, month, day;
      if (sscanf(value, "%04u-%02u-%02u", &year, &month, &day) == 3)
        file.update_date = BrokenDate(year, month, day);
    } else if (StringIsEqual(name, "sha256")) {
      software.sha256.assign(value);
      try {
        file.sha256_hash = ParseHexString<32>(std::string_view(value));
      } catch (std::exception &e) {
        // Parsing failed, sha256_hash stays zeroed
      }
    }
  }

  return Commit(repository, file, software);
}
