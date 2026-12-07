// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "OutputStream.hxx"

#include <cstdint>
#include <stdexcept>

/**
 * Passes data on to another #OutputStream and throws once more than a
 * given number of bytes is written, e.g. to stop a download or a copy
 * before it fills the storage.
 */
class LimitOutputStream final : public OutputStream {
  OutputStream &next;
  uint_least64_t remaining;

public:
  /**
   * @param _next borrowed; it must outlive this object
   */
  LimitOutputStream(OutputStream &_next, uint_least64_t limit) noexcept
    :next(_next), remaining(limit) {}

  void Write(std::span<const std::byte> src) override {
    if (src.size() > remaining)
      throw std::runtime_error{"More data than expected"};

    remaining -= src.size();
    next.Write(src);
  }
};
