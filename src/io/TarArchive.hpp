// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

class Reader;
class OutputStream;

/**
 * Sequential tar archive reader.
 *
 * After Next() returns true, the caller must call either ReadData()
 * or Skip() before calling Next() again.
 */
class TarReader {
  Reader &input;
  uint64_t remaining = 0;

public:
  explicit TarReader(Reader &_input) noexcept
    : input(_input) {}

  /**
   * Advance to the next entry.
   * @return true if an entry was found; false at end-of-archive.
   * Throws if the input ends before the end-of-archive marker.
   */
  bool Next(std::string &name, uint64_t &size, unsigned &mode);

  bool Next(std::string &name, uint64_t &size) {
    unsigned mode;
    return Next(name, size, mode);
  }

  /** Extract the current entry to the given output stream. */
  void ReadData(OutputStream &out,
                const std::function<void(uint64_t)> &on_bytes = {});

  /** Skip the current entry. */
  void Skip(const std::function<void(uint64_t)> &on_bytes = {});
};

/**
 * Sequential tar archive writer.
 *
 * Call Finish() after the last entry.
 */
class TarWriter {
  OutputStream &output;

public:
  explicit TarWriter(OutputStream &_output) noexcept
    : output(_output) {}

  /** Add a file from the given reader with the specified size. */
  void Add(std::string_view name, Reader &in, uint64_t size,
           const std::function<void(uint64_t)> &on_bytes = {});

  /** Add a file and store its ordinary Unix permission bits. */
  void Add(std::string_view name, Reader &in, uint64_t size, unsigned mode,
           const std::function<void(uint64_t)> &on_bytes = {});

  /** Write end-of-archive marker. Must be called exactly once. */
  void Finish();
};
