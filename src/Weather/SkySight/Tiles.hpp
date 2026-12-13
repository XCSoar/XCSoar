// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/canvas/custom/GeoBitmap.hpp"

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct GeoPoint;

namespace SkySight {

struct Layer;
struct TileGrant;

/** Which tile endpoint of the SkySight API v2 serves a tile. */
enum class TileKind : uint8_t {
  /** A forecast for one instant. */
  FORECAST,

  /** A forecast for a whole day. */
  DAILY,

  SATELLITE,
  RADAR,
};

[[nodiscard]] TileKind
GetTileKind(const Layer &layer) noexcept;

/**
 * Fill in the "{name}" placeholders of a signed tile URL template
 * from the tile grant.  The rest of the template, including its
 * query, is an opaque credential and is copied unchanged.
 *
 * @param time the valid time of the frame, the forecast day or the
 * time of the observation (UTC)
 * @return an empty string if the grant has no template of this kind
 * or the template has a placeholder this function does not know
 */
[[nodiscard]] std::string
MakeTileUrl(const TileGrant &grant, TileKind kind,
            std::string_view layer_id, time_t time,
            const GeoBitmap::TileData &tile);

/**
 * The name of the cache file of a tile.
 *
 * The publication time and the layer revision are part of the
 * name, so a revised forecast is downloaded again instead of
 * being served from the cache.  The signed query is not: it
 * changes with every grant.
 *
 * @param revision the layer revision (forecasts only)
 * @param updated the publication time of the frame (forecasts
 * only)
 */
[[nodiscard]] std::string
MakeTileFileName(TileKind kind, std::string_view layer_id,
                 unsigned revision, time_t time, time_t updated,
                 const GeoBitmap::TileData &tile);

/** What the name of a tile cache file says about its content. */
struct TileFileInfo {
  TileKind kind;

  /** See MakeTileUrl(). */
  time_t time;

  /** The publication time; 0 for observations. */
  time_t updated;

  /** The layer revision; 0 for observations. */
  unsigned revision;

  /** Points into the name that was parsed. */
  std::string_view layer_id;

  GeoBitmap::TileData tile;
};

/**
 * @return std::nullopt if this name was not made by
 * MakeTileFileName()
 */
[[nodiscard]] std::optional<TileFileInfo>
ParseTileFileName(std::string_view name) noexcept;

/** The number of bytes IsTileImage() looks at. */
inline constexpr std::size_t TILE_IMAGE_HEADER_SIZE = 12;

/**
 * Can a file of @p size bytes that begins with @p header be an image
 * the tile host sends: WebP, JPEG or PNG?  The image is not decoded.
 * This tells it from an error page, from a file that is all zeroes
 * and from a WebP file that was cut short.
 *
 * @param header the first #TILE_IMAGE_HEADER_SIZE bytes of the file,
 * or all of it if it is shorter
 */
[[nodiscard]] bool
IsTileImage(std::span<const std::byte> header, uint64_t size) noexcept;

/** The side of the square a preload covers if it can, in km. */
inline constexpr unsigned PRELOAD_SIDE_KM = 500;

/** ChoosePreloadSide() makes the square smaller by this much at a time. */
inline constexpr unsigned PRELOAD_SIDE_STEP_KM = 25;

static_assert(PRELOAD_SIDE_KM % PRELOAD_SIDE_STEP_KM == 0);

/**
 * The tiles to keep for a flight without a network: a square around
 * @p center at the zoom levels a map shows in flight, the most
 * detailed level first.  However small the square, the tile
 * @p center is in is among them at each zoom level; where the map
 * lacks a detailed tile, it shows a coarser one.
 *
 * @param zoom_min the lowest zoom level the layer has
 * @param zoom_max the highest zoom level the layer has
 * @param side_km the side of the square
 */
[[nodiscard]] std::vector<GeoBitmap::TileData>
GetPreloadTiles(const GeoPoint &center, unsigned zoom_min,
                unsigned zoom_max, unsigned side_km);

/**
 * How wide a square a preload can afford: #PRELOAD_SIDE_KM, or the
 * widest one below that whose tiles are no more than @p max_tiles.
 * A pilot who asks for many layers gets all of them for a smaller
 * area.
 *
 * @param count_tiles the number of tiles of everything that is to
 * be preloaded, for a square with the given side in km; a smaller
 * square does not have more
 * @return the side in km; 0 if even the tiles the centre is in are
 * too many
 */
template<typename F>
[[nodiscard]] unsigned
ChoosePreloadSide(F &&count_tiles, std::size_t max_tiles)
{
  unsigned side_km = PRELOAD_SIDE_KM;
  while (side_km > 0 && count_tiles(side_km) > max_tiles)
    side_km -= PRELOAD_SIDE_STEP_KM;

  return side_km;
}

} // namespace SkySight
