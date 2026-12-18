// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "File.hpp"
#include "ComboList.hpp"
#include "Language/Language.hpp"
#include "LocalPath.hpp"
#include "DeviceFile.hpp"
#include "util/StringAPI.hxx"
#include "util/StringCompare.hxx"
#include "util/StaticString.hxx"
#include "system/FileUtil.hpp"

#include <algorithm>

#include <cassert>
#include <stdlib.h>

/**
 * Checks whether the given string str equals a xcsoar internal file's filename
 * @param str The string to check
 * @return True if string equals a xcsoar internal file's filename
 */
[[gnu::pure]]
static bool
IsInternalFile(const char *str) noexcept
{
  static const char *const ifiles[] = {
    "xcsoar-checklist.txt",
    "xcsoar-checklist.xcc",
    "xcsoar-flarm.txt",
    "xcsoar-marks.txt",
    "xcsoar-persist.log",
    "xcsoar-startup.log",
    "xcsoar.log",
    "xcsoar-rasp.dat",
    "user.cup",
    nullptr
  };

  for (unsigned i = 0; ifiles[i] != nullptr; i++)
    if (StringIsEqual(str, ifiles[i]))
      return true;

  return false;
}

class FileVisitor: public File::Visitor
{
private:
  FileDataField &datafield;

public:
  explicit FileVisitor(FileDataField &_datafield) noexcept
    : datafield(_datafield) {}

  void Visit(Path path, Path filename) override {
    bool skip = IsInternalFile(filename.c_str());
    if (skip && datafield.HasFileType(FileType::CHECKLIST) &&
        StringIsEqual(filename.c_str(), "xcsoar-checklist.txt"))
      skip = false;
    if (!skip && !DeviceFile::IsLegacyFile(path))
      datafield.AddFile(path);
  }
};

inline void
FileDataField::Item::Set(Path _path) noexcept
{
  path = _path;
  filename = path.GetBase();
  if (filename == nullptr)
    filename = path;
}

FileDataField::FileDataField(DataFieldListener *listener) noexcept
  :DataField(Type::FILE, true, listener),
   // Set selection to zero
   current_index(0),
   loaded(false), postponed_sort(SortOrder::NO_ORDER),
   postponed_preserve_first(false), postponed_value(nullptr)
{
  file_types.append() = FileType::UNKNOWN;
}

void
FileDataField::SetFileTypes(std::initializer_list<FileType> _file_types) noexcept
{
  file_types.clear();

  for (const auto type : _file_types) {
    if (file_types.full())
      break;

    bool duplicate = false;
    for (const auto existing : file_types)
      if (existing == type) {
        duplicate = true;
        break;
      }

    if (!duplicate)
      file_types.append() = type;
  }

  if (file_types.empty())
    file_types.append() = FileType::UNKNOWN;
}

bool
FileDataField::HasFileType(FileType type) const noexcept
{
  for (const auto candidate : file_types)
    if (candidate == type)
      return true;

  return false;
}

void
FileDataField::ScanDirectoryTop(const char *filter) noexcept
{
  if (!loaded) {
    if (!postponed_patterns.full() &&
        strlen(filter) < PatternList::value_type().capacity()) {
      postponed_patterns.append() = filter;
      return;
    } else
      EnsureLoaded();
  }

  FileVisitor fv(*this);

  bool has_typed_dir = false;
  for (const auto type : file_types) {
    const auto subdir = GetFileTypeDefaultDir(type);
    if (type != FileType::UNKNOWN && subdir != nullptr) {
      has_typed_dir = true;
      break;
    }
  }

  if (has_typed_dir) {
    Directory::VisitSpecificFiles(GetPrimaryDataPath(), filter, fv, false);

    StaticArray<AllocatedPath, 8> visited_paths;
    const auto was_visited = [&visited_paths](const AllocatedPath &path) {
      for (const auto &visited_path : visited_paths)
        if (visited_path == path)
          return true;

      return false;
    };

    for (const auto type : file_types) {
      const auto subdir = GetFileTypeDefaultDir(type);
      if (type == FileType::UNKNOWN || subdir == nullptr)
        continue;

      auto typed_path = LocalPath(subdir);
      if (typed_path == nullptr || !Directory::Exists(typed_path))
        continue;

      if (was_visited(typed_path))
        continue;

      Directory::VisitSpecificFiles(typed_path, filter, fv, true);

      if (!visited_paths.full())
        visited_paths.append() = std::move(typed_path);
    }

    if (HasFileType(FileType::WAYPOINTDETAILS)) {
      /* Compatibility fallback: an earlier subdir migration could move
         ambiguous .txt waypoint details into airspace/. */
      const auto airspace_path =
        LocalPath(GetFileTypeDefaultDir(FileType::AIRSPACE));
      if (airspace_path != nullptr && !was_visited(airspace_path) &&
          Directory::Exists(airspace_path))
        Directory::VisitSpecificFiles(airspace_path, filter, fv, true);
    }
  } else {
    VisitDataFiles(filter, fv);
  }

  if (postponed_sort == SortOrder::NO_ORDER)
    Sort();
}

void
FileDataField::ScanMultiplePatterns(const char *patterns) noexcept
{
  size_t length;
  while ((length = strlen(patterns)) > 0) {
    ScanDirectoryTop(patterns);
    patterns += length + 1;
  }
}

int
FileDataField::Find(Path path) const noexcept
{
  for (unsigned i = 0, n = files.size(); i < n; i++)
    if (files[i].path == path)
      return i;

  return -1;
}

void
FileDataField::SetValue(Path text) noexcept
{
  if (!loaded) {
    postponed_value = text;
    return;
  }

  auto i = Find(text);
  if (i >= 0) {
    current_index = i;
  } else if (text != nullptr && !StringIsEmpty(text.c_str())) {
    /* file configured in profile but not found on disk - add it to
       the list so the user can see what's configured */
    if (!files.full()) {
      auto &item = files.append();
      item.Set(text);
      current_index = files.size() - 1;
    }
  }
}

void
FileDataField::ModifyValue(Path new_value) noexcept
{
  if (new_value == GetValue())
    return;

  if (!loaded) {
    postponed_value = new_value;
    Modified();
    return;
  }

  auto i = Find(new_value);
  if (i >= 0) {
    current_index = i;
    Modified();
  }
}

void
FileDataField::Rescan(const char *patterns, Path select) noexcept
{
  EnsureLoaded();

  const AllocatedPath value(GetValue());

  files.clear();
  current_index = 0;
  ScanMultiplePatterns(patterns);

  const Path wanted = select != nullptr ? select : Path(value);
  if (const int i = Find(wanted); i >= 0)
    current_index = i;
  else if (wanted != nullptr &&
           (select != nullptr || File::Exists(wanted))) {
    /* one from a place that is not scanned */
    auto &item = files.full() ? files.back() : files.append();
    item.Set(wanted);
    current_index = files.size() - 1;
  }

  if (GetValue() != value)
    Modified();
}

void
FileDataField::ForceModify(Path path) noexcept
{
  EnsureLoaded();

  auto i = Find(path);
  if (i >= 0) {
    if (unsigned(i) == current_index)
      return;
  } else {
    auto &item = files.full() ? files.back() : files.append();
    item.Set(path);
    i = files.size() - 1;
  }

  current_index = i;
  Modified();
}

unsigned
FileDataField::GetNumFiles() const noexcept
{
  EnsureLoadedDeconst();

  return files.size();
}

Path
FileDataField::GetValue() const noexcept
{
  if (!loaded && postponed_value != nullptr)
    return postponed_value;

  if (current_index >= files.size())
    // TODO: return nullptr instead of empty string?
    return Path("");

  const Path path = files[current_index].path;
  assert(path != nullptr);
  return path;
}

void
FileDataField::AddFile(Path path) noexcept
{
  assert(loaded);

  // TODO enhancement: remove duplicates?

  // if too many files -> cancel
  if (files.full())
    return;

  Item &item = files.append();
  item.Set(path);
}

void
FileDataField::AddNull() noexcept
{
  assert(!files.full());

  Item &item = files.append();
  item.filename = Path("");
  item.path = Path("");
}

const char *
FileDataField::GetAsString() const noexcept
{
  if (!loaded && postponed_value != nullptr)
    return postponed_value.c_str();

  if (current_index < files.size())
    return files[current_index].path.c_str();
  else
    return "";
}

const char *
FileDataField::GetFilenameString() const noexcept
{
  if (!loaded && postponed_value != nullptr) {
    /* get basename from postponed_value */
    auto p = postponed_value.GetBase();
    if (p == nullptr)
      p = postponed_value;

    return p.c_str();
  }

  if (current_index < files.size())
    return files[current_index].filename.c_str();
  else
    return "";
}

/**
 * "club" for "club.prf".
 */
static std::string
WithoutSuffix(Path filename) noexcept
{
  const char *suffix = filename.GetSuffix();
  return suffix != nullptr
    ? std::string(filename.c_str(), suffix)
    : std::string(filename.c_str());
}

const char *
FileDataField::GetAsDisplayString() const noexcept
{
  const char *filename = GetFilenameString();
  if (!hide_suffix)
    return filename;

  display_name = WithoutSuffix(Path(filename));
  return display_name.c_str();
}

void
FileDataField::SetIndex(unsigned new_value) noexcept
{
  if (new_value > 0)
    EnsureLoaded();
  else
    postponed_value = nullptr;

  if (new_value < files.size())
    current_index = new_value;
}

void
FileDataField::ModifyIndex(unsigned new_value) noexcept
{
  if (new_value > 0)
    EnsureLoaded();
  else
    postponed_value = nullptr;

  if (new_value == current_index)
    return;

  if (new_value < files.size()) {
    current_index = new_value;
    Modified();
  }
}

void
FileDataField::Inc() noexcept
{
  EnsureLoaded();

  if (current_index < files.size() - 1) {
    current_index++;
    Modified();
  }
}

void
FileDataField::Dec() noexcept
{
  if (current_index > 0) {
    current_index--;
    Modified();
  }
}

void
FileDataField::Sort(SortOrder order, bool preserve_first) noexcept
{
  if (order == SortOrder::NO_ORDER)
    return;

  if (!loaded) {
    postponed_sort = order;
    postponed_preserve_first = preserve_first;
    return;
  }

  if (files.size() > 1) {
    if (preserve_first) {
      // Keep first entry in place for flight replay demo; sort remainder by the requested order
      if (order == SortOrder::DESCENDING) {
        std::sort(std::next(files.begin()), files.end(), [](const Item &a, const Item &b) {
                  return StringCollate(a.filename.c_str(), b.filename.c_str()) > 0;
        });
      } else {
        // Sort the filelist in ascending order
        std::sort(std::next(files.begin()), files.end(), [](const Item &a, const Item &b) {
                  return StringCollate(a.filename.c_str(), b.filename.c_str()) < 0;
        });
      }
    } else if (order == SortOrder::DESCENDING) {
      std::sort(files.begin(), files.end(), [](const Item &a,
                                             const Item &b) {
                return StringCollate(a.filename.c_str(), b.filename.c_str()) > 0;
              });
    } else {
      // Sort the filelist in ascending order
      std::sort(files.begin(), files.end(), [](const Item &a,
                                             const Item &b) {
                return StringCollate(a.filename.c_str(), b.filename.c_str()) < 0;
              });
    }
  }

  postponed_sort = SortOrder::NO_ORDER;
  postponed_preserve_first = false;
}

ComboList
FileDataField::CreateComboList([[maybe_unused]] const char *reference) const noexcept
{
  /* sorry for the const_cast .. this method keeps the promise of not
     modifying the object, given that one does not count filling the
     (cached) file list as "modification" */
  EnsureLoadedDeconst();

  ComboList combo_list;

  StaticString<1024> buffer;

  unsigned combo_index = 0;
  for (unsigned i = 0; i < files.size(); i++) {
    const Path path = files[i].filename;
    assert(path != nullptr);

    const bool is_not_found = !StringIsEmpty(path.c_str()) &&
                              !File::Exists(files[i].path);

    /* hide not-found files that are no longer selected */
    if (is_not_found && i != current_index)
      continue;

    /* is a file with the same base name present in another data
       directory? */

    bool found = false;
    for (unsigned j = 1; j < files.size(); j++) {
      if (j != i && files[j].filename == path) {
        found = true;
        break;
      }
    }

    const char *display_string = path.c_str();
    std::string name;
    if (hide_suffix && !found && !is_not_found) {
      name = WithoutSuffix(path);
      display_string = name.c_str();
    } else if (found) {
      /* yes - append the absolute path to allow the user to see the
         difference */
      buffer.Format("%s (%s)", path.c_str(), files[i].path.c_str());
      display_string = buffer;
    } else if (is_not_found) {
      /* file configured in profile does not exist on disk */
      buffer.Format("%s [%s]", path.c_str(), _("Not found"));
      display_string = buffer;
    }

    if (i == current_index)
      combo_list.current_index = combo_index;
    combo_index++;
    combo_list.Append(i, display_string);
  }

  return combo_list;
}

void
FileDataField::SetFromCombo(int i, const char *) noexcept
{
  ModifyIndex(i);
}

unsigned
FileDataField::size() const noexcept
{
  EnsureLoadedDeconst();

  return files.size();
}

const FileDataField::Item &
FileDataField::GetItem(unsigned index) const noexcept
{
  EnsureLoadedDeconst();

  return files[index];
}

void
FileDataField::EnsureLoaded() noexcept
{
  if (loaded)
    return;

  loaded = true;

  for (auto i = postponed_patterns.begin(), end = postponed_patterns.end();
       i != end; ++i)
    ScanDirectoryTop(*i);

  if (postponed_sort != SortOrder::NO_ORDER)
    Sort(postponed_sort, postponed_preserve_first);

  if (postponed_value != nullptr)
    SetValue(postponed_value);
}
