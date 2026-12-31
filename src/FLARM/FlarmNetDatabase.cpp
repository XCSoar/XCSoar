// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "FlarmNetDatabase.hpp"
#include "util/StringAPI.hxx"

#include <cassert>

void
FlarmNetDatabase::Insert(const FlarmNetRecord &record) noexcept
{
  if (!record.id.IsDefined())
    /* ignore malformed records */
    return;

  map.insert(std::make_pair(record.id, record));
}

unsigned
FlarmNetDatabase::FindRecordsByCallSign(const char *cn,
                                        const FlarmNetRecord *array[],
                                        unsigned size) const noexcept
{
  unsigned count = 0;

  for (const auto &[id, record] : map) {
    assert(id.IsDefined());

    if (count >= size)
      break;

    if (StringIsEqual(record.callsign, cn))
      array[count++] = &record;
  }

  return count;
}

unsigned
FlarmNetDatabase::FindIdsByCallSign(const char *cn, FlarmId array[],
                                    unsigned size) const noexcept
{
  unsigned count = 0;

  for (const auto &[id, record] : map) {
    assert(id.IsDefined());

    if (count >= size)
      break;

    if (StringIsEqual(record.callsign, cn))
      array[count++] = id;
  }

  return count;
}
