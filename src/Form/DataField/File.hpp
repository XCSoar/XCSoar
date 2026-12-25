// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Base.hpp"
#include "Repository/FileType.hpp"
#include "system/Path.hpp"
#include "util/StaticArray.hxx"
#include "util/StaticString.hxx"

#include <string>
#include <cstdint>
#include <initializer_list>
#include <utility>

/**
 * #DataField specialisation that supplies options as a list of
 * files matching a suffix.  First entry is always blank for null entry.
 *
 */
class FileDataField final : public DataField {
  typedef StaticArray<StaticString<32>, 8> PatternList;
  typedef StaticArray<FileType, 8> FileTypeList;

public:
  enum class SortOrder : uint8_t {
    NO_ORDER,
    ASCENDING,
    DESCENDING,
  };

  /** FileList item */
  struct Item {
    /** Filename */
    Path filename;
    /** Path including Filename */
    AllocatedPath path;

    Item() noexcept:filename(nullptr), path(nullptr) {}

    Item(Item &&src) noexcept
      :filename(src.filename), path(std::move(src.path))
    {
      src.filename = nullptr;
      src.path = nullptr;
    }

    Item(const Item &) = delete;

    Item &operator=(Item &&src) noexcept {
      std::swap(filename, src.filename);
      std::swap(path, src.path);
      return *this;
    }

    void Set(Path _path) noexcept;
  };

private:
  static constexpr unsigned MAX_FILES = 512;

  /** Index of the active file */
  unsigned int current_index;
  /** FileList item array */
  StaticArray<Item, MAX_FILES> files;

  FileTypeList file_types;

  /**
   * Has the file list already been loaded?  This class tries to
   * postpone disk access for as long as possible, to reduce UI
   * latency.
   */
  bool loaded;

  /**
   * Stores the requested sort order if Sort() has been called before
   * the file list was loaded. It will trigger a sort after loading.
   */
  SortOrder postponed_sort;

  /**
   * Stores whether the first entry should be skipped during sorting if
   * Sort() has been called before the file list was loaded.
   */
  bool postponed_preserve_first = false;

  /**
   * Used to store the value while !loaded.
   */
  AllocatedPath postponed_value;

  /**
   * Stores the patterns while !loaded.
   */
  PatternList postponed_patterns;

  /**
   * Show "club" for "club.prf"?  For lists where all files have the
   * same suffix.
   */
  bool hide_suffix = false;

  /** The buffer GetAsDisplayString() returns with #hide_suffix. */
  mutable std::string display_name;

public:
  /**
   * Constructor of the FileDataField class
   * @param OnDataAccess
   */
  explicit FileDataField(DataFieldListener *listener=nullptr) noexcept;

  [[gnu::pure]]
  bool HasSingleFileType() const noexcept {
    return file_types.size() == 1;
  }

  FileType GetFileType() const noexcept {
    return HasSingleFileType()
      ? file_types.front()
      : FileType::UNKNOWN;
  }

  void SetFileType(FileType _file_type) noexcept {
    SetFileTypes({_file_type});
  }

  void SetFileTypes(std::initializer_list<FileType> _file_types) noexcept;

  [[gnu::pure]]
  bool HasFileType(FileType type) const noexcept;

  void SetHideSuffix(bool _hide_suffix) noexcept {
    hide_suffix = _hide_suffix;
  }

  /**
   * Adds a filename/filepath couple to the filelist
   */
  void AddFile(Path path) noexcept;

  /**
   * Adds an empty row to the filelist
   */
  void AddNull() noexcept;

  /**
   * Scans again after files were created or deleted.  The selected
   * file stays selected if it is still there, even if it is not in
   * a scanned place; the listener is notified only if it is gone.
   *
   * @param select a file to select instead, which need not exist;
   * the listener is notified once, of that one
   */
  void Rescan(const char *patterns, Path select=nullptr) noexcept;

  /**
   * Returns the number of files in the list
   * @return The number of files in the list
   */
  [[gnu::pure]]
  unsigned GetNumFiles() const noexcept;

  [[gnu::pure]]
  int Find(Path path) const noexcept;

  /**
   * Iterates through the file list and tries to find an item where the path
   * is equal to the given text, if found the selection is changed to
   * that item
   * @param text PathFile to search for
   */
  void SetValue(Path new_value) noexcept;
  void ModifyValue(Path new_value) noexcept;

  /**
   * Force the value to the given path.  If the path is not in the
   * file list, add it.  This method does not check whether the file
   * really exists.
   */
  void ForceModify(Path path) noexcept;

  /**
   * Returns the PathFile of the currently selected item
   * @return The PathFile of the currently selected item
   */
  [[gnu::pure]]
  Path GetValue() const noexcept;

  /**
   * Sets the selection to the given index
   * @param Value The array index to select
   */
  void SetIndex(unsigned new_value) noexcept;
  void ModifyIndex(unsigned new_value) noexcept;

  /** Sorts the filelist by filenames */
  void Sort(SortOrder order = SortOrder::ASCENDING,
            bool preserve_first = false) noexcept;
  void ScanDirectoryTop(const char *filter) noexcept;

  /**
   * Scan multiple shell patterns.  Each pattern is terminated by a
   * null byte, and the list ends with an empty pattern.
   */
  void ScanMultiplePatterns(const char *patterns) noexcept;

  /** For use by other classes */
  [[gnu::pure]]
  unsigned size() const noexcept;

  [[gnu::pure]]
  const Item &GetItem(unsigned index) const noexcept;

  /* virtual methods from class DataField */
  void Inc() noexcept override;
  void Dec() noexcept override;
  const char *GetAsString() const noexcept override;
  const char *GetAsDisplayString() const noexcept override;
  ComboList CreateComboList(const char *reference) const noexcept override;
  void SetFromCombo(int i, const char *s) noexcept override;

  /**
   * Scans the files now if that is still postponed.
   */
  void EnsureLoaded() noexcept;

protected:
  [[gnu::pure]]
  const char *GetFilenameString() const noexcept;

  /**
   * Hack for our "const" methods, to allow them to load on demand.
   */
  void EnsureLoadedDeconst() const noexcept {
    const_cast<FileDataField *>(this)->EnsureLoaded();
  }
};
