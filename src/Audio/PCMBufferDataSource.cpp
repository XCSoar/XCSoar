// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "PCMBufferDataSource.hpp"
#include "AudioAlgorithms.hpp"

#include <algorithm>

unsigned
PCMBufferDataSource::Add(PCMData &&data, unsigned volume_percent)
{
  const std::lock_guard protect{lock};

  queued_data.push_back({data, volume_percent});
  unsigned size = queued_data.size();
  if (1 == size)
    offset = 0;

  return size;
}

void
PCMBufferDataSource::Clear()
{
  const std::lock_guard protect{lock};
  queued_data.clear();
}

size_t
PCMBufferDataSource::GetData(int16_t *buffer, size_t n)
{
  size_t copied = 0;

  const std::lock_guard protect{lock};

  while ((copied < n) && !queued_data.empty()) {
    Chunk &current = queued_data.front();
    const size_t current_available = current.data.size() - offset;
    const size_t take = std::min(current_available, n - copied);
    std::copy(current.data.data() + offset,
              current.data.data() + offset + take,
              buffer + copied);
    if (current.volume_percent < 100)
      LowerVolume(buffer + copied, take, current.volume_percent);
    copied += take;
    offset += take;
    if (offset >= current.data.size()) {
      queued_data.pop_front();
      offset = 0;
    }
  }

  return copied;
}
