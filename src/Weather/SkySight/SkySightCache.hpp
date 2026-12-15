// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Tiles.hpp"
#include "system/Path.hpp"

#include <cstdint>
#include <ctime>
#include <map>
#include <string_view>
#include <tuple>

namespace SkySightCache {

inline constexpr char THROTTLE_CACHE_FILENAME[] = "throttle-v2.cache";
inline constexpr char LAYERS_CACHE_FILENAME[] = "layers-v2.cache";

/**
 * One file for each UTC day, "availability-YYYYMMDD-v2.cache"; see
 * Cleanup().
 */
inline constexpr char AVAILABILITY_CACHE_PREFIX[] = "availability-";
inline constexpr char AVAILABILITY_CACHE_SUFFIX[] = "-v2.cache";

struct Usage {
  uint64_t bytes = 0;
  unsigned files = 0;
};

[[nodiscard]] Usage
GetUsage(Path directory) noexcept;

/**
 * Delete downloaded tiles and temporary files while preserving
 * provider metadata and the persisted API throttle.
 *
 * @return the successfully deleted size and file count
 */
[[nodiscard]] Usage
ClearDownloadedData(Path directory) noexcept;

/** The place of a tile in the pyramid: zoom level, x and y. */
using TileKey = std::tuple<unsigned, uint32_t, uint32_t>;

/**
 * List the downloaded tiles of one forecast step that are not of
 * the publication @p updated: the forecast was published again
 * after they were downloaded.
 *
 * @param time the valid time of the forecast step
 * @return the publication time of each such tile, the newest if
 * there are several
 */
[[nodiscard]] std::map<TileKey, time_t>
FindSupersededTiles(Path directory, SkySight::TileKind kind,
                    std::string_view layer_id, unsigned revision,
                    time_t time, time_t updated) noexcept;

/**
 * Is this cache file an image, going by SkySight::IsTileImage()?  A
 * file that cannot be read is none.
 */
[[nodiscard]] bool
IsTileImage(Path path) noexcept;

[[nodiscard]] bool
IsTrustedTimeAvailableForCleanup() noexcept;

/**
 * Remove expired tiles, and everything an earlier version of this
 * client left behind.
 *
 * @return true if trusted time was available for age-based cleanup
 */
[[nodiscard]] bool
Cleanup(Path directory) noexcept;

} // namespace SkySightCache
