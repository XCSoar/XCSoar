// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "RasterLocation.hpp"
#include "thread/SharedMutex.hpp"

#include <cstdint>

struct zzip_dir;
struct GeoPoint;
class RasterTileCache;
class RasterProjection;
class OperationEnvironment;

class TerrainLoader {
  SharedMutex &mutex;

  RasterTileCache &raster_tile_cache;

  const bool scan_overview, scan_tiles;

  OperationEnvironment &env;

  /**
   * The number of remaining segments after the current one.
   */
  mutable unsigned remaining_segments = 0;

  /** Fine tiles copied by the current UpdateTiles() pass. */
  unsigned tiles_stored = 0;

  /** How many tiles this pass asked the decoder to store. */
  unsigned tiles_wanted = 0;

  /**
   * Set when RasterTileCache::SetSize() rejects the DEM.  Further
   * jasper callbacks must no-op and SkipMarkerSegment aborts decode.
   */
  bool size_rejected = false;

public:
  TerrainLoader(SharedMutex &_mutex, RasterTileCache &_rtc,
                bool _scan_overview, bool _scan_all,
                OperationEnvironment &_env)
    :mutex(_mutex), raster_tile_cache(_rtc),
     scan_overview(_scan_overview),
     scan_tiles(!_scan_overview || _scan_all),
     env(_env) {}

  /**
   * Throws on error.
   */
  void LoadOverview(struct zzip_dir *dir,
                    const char *path, const char *world_file);

  /**
   * Throws on error.
   */
  void UpdateTiles(struct zzip_dir *dir, const char *path,
                   SignedRasterLocation p, unsigned radius);

  /* callback methods for libjasper (via jas_rtc.cpp) */

  /**
   * True once every tile requested for this pass has been stored.
   * The decoder uses this to stop instead of reading the rest of
   * the file.
   */
  bool HasAllTiles() const noexcept {
    return tiles_wanted > 0 && tiles_stored >= tiles_wanted;
  }

  /** True when SetSize rejected the DEM; decode should stop. */
  bool IsSizeRejected() const noexcept {
    return size_rejected;
  }

  long SkipMarkerSegment(long file_offset) const;
  void MarkerSegment(long file_offset, unsigned id);

  void ProcessComment(const char *data, unsigned size);

  void StartTile(unsigned index);

  void SetSize(unsigned width, unsigned height,
               uint_least16_t tile_width, uint_least16_t tile_height,
               unsigned tile_columns, unsigned tile_rows);

  void PutTileData(unsigned index,
                   RasterLocation start, RasterLocation end,
                   const struct jas_matrix &m);

private:
  /**
   * Throws on error.
   */
  void LoadJPG2000(struct zzip_dir *dir, const char *path);

  void ParseBounds(const char *data);
};

/**
 * Throws on error.
 *
 * @param all load not only overview, but all tiles?  On large files,
 * this is a very expensive operation.  This option was designed for
 * small RASP files only.
 */
void
LoadTerrainOverview(struct zzip_dir *dir,
                    const char *path, const char *world_file,
                    RasterTileCache &raster_tile_cache,
                    bool all,
                    OperationEnvironment &env);

static inline void
LoadTerrainOverview(struct zzip_dir *dir,
                    RasterTileCache &tile_cache,
                    OperationEnvironment &env)
{
  LoadTerrainOverview(dir, "terrain.jp2", "terrain.j2w",
                      tile_cache, false, env);
}

/**
 * Throws on error.
 */
void
UpdateTerrainTiles(struct zzip_dir *dir, const char *path,
                   RasterTileCache &raster_tile_cache, SharedMutex &mutex,
                   SignedRasterLocation p, unsigned radius);

static inline void
UpdateTerrainTiles(struct zzip_dir *dir,
                   RasterTileCache &tile_cache, SharedMutex &mutex,
                   SignedRasterLocation p, unsigned radius)
{
  UpdateTerrainTiles(dir, "terrain.jp2", tile_cache, mutex, p, radius);
}

void
UpdateTerrainTiles(struct zzip_dir *dir, const char *path,
                   RasterTileCache &raster_tile_cache, SharedMutex &mutex,
                   const RasterProjection &projection,
                   const GeoPoint &location, double radius);

static inline void
UpdateTerrainTiles(struct zzip_dir *dir,
                   RasterTileCache &tile_cache, SharedMutex &mutex,
                   const RasterProjection &projection,
                   const GeoPoint &location, double radius)
{
  UpdateTerrainTiles(dir, "terrain.jp2", tile_cache, mutex,
                     projection, location, radius);
}
