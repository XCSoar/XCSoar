// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "RasterTileCache.hpp"
#include "Height.hpp"
#include "Math/Angle.hpp"
#include "io/BufferedOutputStream.hxx"
#include "io/BufferedReader.hxx"
#include "util/SpanCast.hxx"

extern "C" {
#include "jasper/jas_seq.h"
}

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string.h>

static void
CopyOverviewRow(TerrainHeight *gcc_restrict dest, const jas_seqent_t *gcc_restrict src,
                unsigned width, unsigned skip) noexcept
{
  /* note: this loop rounds up */
  for (unsigned x = 0; x < width; ++x, src += skip)
    *dest++ = TerrainHeight(*src);
}

/**
 * How many samples fit in @p n source pixels, starting at @p phase
 * and stepping by @p skip.
 */
static constexpr unsigned
SubsampleCount(unsigned n, unsigned phase, unsigned skip) noexcept
{
  if (n <= phase || skip == 0)
    return 0;

  return 1u + (n - 1u - phase) / skip;
}

/**
 * Dest cell and in-tile offset of the first mid-block sample that
 * falls inside a tile starting at @p start.  Mid samples sit at
 * global (block << shift) + prefer.
 */
static constexpr void
SubsampleOrigin(unsigned start, unsigned shift, unsigned prefer,
                unsigned &dest0, unsigned &phase) noexcept
{
  const unsigned skip = 1u << shift;
  dest0 = start >> shift;
  unsigned global = (dest0 << shift) + prefer;
  if (global < start) {
    ++dest0;
    global += skip;
  }
  phase = global - start;
}

static void
PutSubsampledTile(RasterBuffer &dest, unsigned shift,
                  RasterLocation start, const struct jas_matrix &m) noexcept
{
  const unsigned dest_pitch = dest.GetSize().x;
  const unsigned skip = 1u << shift;
  const unsigned prefer = RasterTraits::SubsamplePhase(shift);
  const unsigned numcols = unsigned(m.numcols_);
  const unsigned numrows = unsigned(m.numrows_);

  unsigned dest_x, phase_x;
  SubsampleOrigin(start.x, shift, prefer, dest_x, phase_x);
  unsigned dest_y, phase_y;
  SubsampleOrigin(start.y, shift, prefer, dest_y, phase_y);

  if (dest_x >= dest.GetSize().x || dest_y >= dest.GetSize().y)
    return;

  if (numcols == 0 || numrows == 0)
    return;

  /* Clamp only the short axis when the preferred mid lies past the
     tile edge; keep sampling the long axis at its normal stride. */
  const bool clamp_x = phase_x >= numcols;
  const bool clamp_y = phase_y >= numrows;
  const unsigned sample_x = clamp_x ? numcols - 1 : phase_x;
  const unsigned sample_y = clamp_y ? numrows - 1 : phase_y;

  unsigned width = clamp_x
    ? 1u
    : SubsampleCount(numcols, phase_x, skip);
  if (dest_x + width > dest.GetSize().x)
    width = dest.GetSize().x - dest_x;
  unsigned height = clamp_y
    ? 1u
    : SubsampleCount(numrows, phase_y, skip);
  if (dest_y + height > dest.GetSize().y)
    height = dest.GetSize().y - dest_y;

  /* Zero-phase ceil span of the tile in dest cells, starting at the
     first mid-sample cell this write covers. */
  const unsigned end_x =
    (start.x + numcols + skip - 1) >> shift;
  unsigned span_w = end_x > dest_x ? end_x - dest_x : 0;
  if (dest_x + span_w > dest.GetSize().x)
    span_w = dest.GetSize().x - dest_x;
  const unsigned end_y =
    (start.y + numrows + skip - 1) >> shift;
  unsigned span_h = end_y > dest_y ? end_y - dest_y : 0;
  if (dest_y + span_h > dest.GetSize().y)
    span_h = dest.GetSize().y - dest_y;

  auto *gcc_restrict out = dest.GetData()
    + dest_y * dest_pitch + dest_x;

  for (unsigned i = 0, y = sample_y; i < height;
       ++i, y += clamp_y ? 0 : skip, out += dest_pitch) {
    if (clamp_x) {
      const TerrainHeight sample(*(m.rows_[y] + sample_x));
      for (unsigned x = 0; x < span_w; ++x)
        out[x] = sample;
    } else {
      CopyOverviewRow(out, m.rows_[y] + sample_x, width, skip);
      /* Edge cells past the last mid-block: use the tile's last
         column, not the last mid sample.  Overlap into the next
         tile's first cell is intentional when tiles decode in
         raster order. */
      if (width > 0) {
        const TerrainHeight edge(*(m.rows_[y] + (numcols - 1)));
        for (unsigned x = width; x < span_w; ++x)
          out[x] = edge;
      }
    }
  }

  if (height > 0 && span_h > height) {
    const auto *src_row = dest.GetData()
      + (dest_y + height - 1) * dest_pitch + dest_x;
    for (unsigned i = height; i < span_h; ++i) {
      auto *dst_row = dest.GetData()
        + (dest_y + i) * dest_pitch + dest_x;
      for (unsigned x = 0; x < span_w; ++x)
        dst_row[x] = src_row[x];
    }
  }
}

void
RasterTileCache::PutOverviewTile(unsigned index,
                                 RasterLocation start, RasterLocation end,
                                 const struct jas_matrix &m) noexcept
{
  tiles.GetLinear(index).Set(start, end);

  PutSubsampledTile(step, RasterTraits::STEP_BITS, start, m);
  PutSubsampledTile(overview, RasterTraits::OVERVIEW_BITS, start, m);
}

void
RasterTileCache::PutTileData(unsigned index,
                             const struct jas_matrix &m) noexcept
{
  auto &tile = tiles.GetLinear(index);
  if (!tile.IsRequested())
    return;

  tile.CopyFrom(m);
}

struct RTDistanceSort {
  const RasterTileCache &rtc;

  constexpr RTDistanceSort(RasterTileCache &_rtc) noexcept:rtc(_rtc) {}

  [[gnu::pure]]
  bool operator()(unsigned short ai, unsigned short bi) const noexcept {
    const RasterTile &a = rtc.tiles.GetLinear(ai);
    const RasterTile &b = rtc.tiles.GetLinear(bi);

    return a.GetDistance() < b.GetDistance();
  }
};

bool
RasterTileCache::PollTiles(SignedRasterLocation p, unsigned radius) noexcept
{
  /* tiles are usually 256 pixels wide; with a radius smaller than
     that, the (optimized) tile distance calculations may fail;
     additionally, this ensures that tiles which are slightly out of
     the screen will be loaded in advance */
  radius += 256;

  /* One JPEG2000 pass walks the file from the start.  Request every
     visible tile in that pass.  Repeating the walk for a handful of
     tiles costs more than decoding them together.  MAX_ACTIVE_TILES
     still bounds how many are held in memory. */
  constexpr unsigned MAX_ACTIVATE = MAX_ACTIVE_TILES;

  /* query all tiles; all tiles which are either in range or already
     loaded are added to RequestTiles */

  request_tiles.clear();
  for (int i = tiles.GetSize() - 1; i >= 0 && !request_tiles.full(); --i)
    if (tiles.GetLinear(i).VisibilityChanged(p, radius))
      request_tiles.append(i);

  /* reduce if there are too many */

  if (request_tiles.size() > MAX_ACTIVE_TILES) {
    /* sort by distance */
    const RTDistanceSort sort(*this);
    std::sort(request_tiles.begin(), request_tiles.end(), sort);

    /* dispose all tiles which are out of range */
    for (unsigned i = MAX_ACTIVE_TILES; i < request_tiles.size(); ++i) {
      RasterTile &tile = tiles.GetLinear(request_tiles[i]);
      tile.Unload();
    }

    request_tiles.shrink(MAX_ACTIVE_TILES);
  }

  /* fill ActiveTiles and request new tiles */

  dirty = false;

  unsigned num_activate = 0;
  for (unsigned i = 0; i < request_tiles.size(); ++i) {
    RasterTile &tile = tiles.GetLinear(request_tiles[i]);
    if (tile.IsLoaded())
      continue;

    if (++num_activate <= MAX_ACTIVATE)
      /* request the tile in the current iteration */
      tile.SetRequest();
    else
      /* this tile will be loaded in the next iteration */
      dirty = true;
  }

  return num_activate > 0;
}

TerrainHeight
RasterTileCache::GetHeight(RasterLocation p) const noexcept
{
  if (p.x >= size.x || p.y >= size.y)
    // outside overall bounds
    return TerrainHeight::Invalid();

  const RasterTile &tile = tiles.Get(p.x / tile_size.x, p.y / tile_size.y);
  if (tile.IsLoaded())
    return tile.GetHeight(p);

  /* Prefer the 4× step grid; fall back to 16× overview when the
     step allocation was skipped for budget. */
  if (step.GetSize().x > 0 && step.GetSize().y > 0) {
    constexpr unsigned shift =
      RasterTraits::SUBPIXEL_BITS - RasterTraits::STEP_BITS;
    return step.GetInterpolated(p << shift);
  }
  constexpr unsigned oshift =
    RasterTraits::SUBPIXEL_BITS - RasterTraits::OVERVIEW_BITS;
  return overview.GetInterpolated(p << oshift);
}

TerrainHeight
RasterTileCache::GetInterpolatedHeight(RasterLocation l) const noexcept
{
  if (l.x >= overview_size_fine.x || l.y >= overview_size_fine.y)
    // outside overall bounds
    return TerrainHeight::Invalid();

  const auto [px, ix] = RasterTraits::CalcSubpixel(l.x);
  const auto [py, iy] = RasterTraits::CalcSubpixel(l.y);

  const RasterTile &tile = tiles.Get(px / tile_size.x, py / tile_size.y);
  if (tile.IsLoaded())
    return tile.GetInterpolatedHeight(px, py, ix, iy);

  if (step.GetSize().x > 0 && step.GetSize().y > 0)
    return step.GetInterpolated({RasterTraits::ToStep(l.x),
                                 RasterTraits::ToStep(l.y)});
  return overview.GetInterpolated({RasterTraits::ToOverview(l.x),
                                   RasterTraits::ToOverview(l.y)});
}

/**
 * True when a w×h TerrainHeight grid fits @p max_bytes without
 * wrapping on 32-bit size_t.
 */
static bool
GridBytesOK(std::size_t w, std::size_t h,
            std::size_t max_bytes) noexcept
{
  if (w == 0 || h == 0)
    return false;
  if (w > SIZE_MAX / h)
    return false;
  const std::size_t n = w * h;
  if (n > SIZE_MAX / sizeof(TerrainHeight))
    return false;
  return n * sizeof(TerrainHeight) <= max_bytes;
}

/**
 * True when overview+step fit @p max_bytes without wrapping.
 */
static bool
CoarseGridBytesOK(UnsignedPoint2D size, std::size_t max_bytes) noexcept
{
  const std::size_t ow = RasterTraits::ToOverviewCeil(size.x);
  const std::size_t oh = RasterTraits::ToOverviewCeil(size.y);
  const std::size_t sw = RasterTraits::ToStepCeil(size.x);
  const std::size_t sh = RasterTraits::ToStepCeil(size.y);

  if (!GridBytesOK(ow, oh, max_bytes) || !GridBytesOK(sw, sh, max_bytes))
    return false;

  const std::size_t overview_n = ow * oh;
  const std::size_t step_n = sw * sh;
  if (overview_n > SIZE_MAX - step_n)
    return false;

  const std::size_t cells = overview_n + step_n;
  if (cells > SIZE_MAX / sizeof(TerrainHeight))
    return false;

  return cells * sizeof(TerrainHeight) <= max_bytes;
}

bool
RasterTileCache::SetSize(UnsignedPoint2D _size,
                         Point2D<uint_least16_t> _tile_size,
                         UnsignedPoint2D _n_tiles) noexcept
{
  size = _size;
  tile_size = _tile_size;

  const std::size_t ow = RasterTraits::ToOverviewCeil(size.x);
  const std::size_t oh = RasterTraits::ToOverviewCeil(size.y);
  const std::size_t sw = RasterTraits::ToStepCeil(size.x);
  const std::size_t sh = RasterTraits::ToStepCeil(size.y);

  /* Overview alone must fit; otherwise reject the DEM entirely. */
  if (!GridBytesOK(ow, oh, MAX_COARSE_GRID_BYTES)) {
    size = {0, 0};
    overview.Reset();
    step.Reset();
    overview_size_fine = {0, 0};
    tiles.GrowDiscard(0, 0);
    return false;
  }

  /* round the overview size up, because PutOverviewTile() does the
     same */
  overview.Resize({unsigned(ow), unsigned(oh)});
  overview_size_fine = size << RasterTraits::SUBPIXEL_BITS;

  /* Prefer overview+step when both fit; otherwise keep overview only
     so large maps still load (upstream behaviour). */
  if (CoarseGridBytesOK(size, MAX_COARSE_GRID_BYTES))
    step.Resize({unsigned(sw), unsigned(sh)});
  else
    step.Reset();

  tiles.GrowDiscard(_n_tiles.x, _n_tiles.y);
  return true;
}

void
RasterTileCache::SetLatLonBounds(double _lon_min, double _lon_max,
                                 double _lat_min, double _lat_max) noexcept
{
  const Angle lon_min(Angle::Degrees(_lon_min));
  const Angle lon_max(Angle::Degrees(_lon_max));
  const Angle lat_min(Angle::Degrees(_lat_min));
  const Angle lat_max(Angle::Degrees(_lat_max));

  bounds = GeoBounds(GeoPoint(std::min(lon_min, lon_max),
                              std::max(lat_min, lat_max)),
                     GeoPoint(std::max(lon_min, lon_max),
                              std::min(lat_min, lat_max)));
}

void
RasterTileCache::Reset() noexcept
{
  size = {0, 0};
  bounds.SetInvalid();
  segments.clear();

  overview.Reset();
  step.Reset();

  for (auto &i : tiles)
    i.Unload();
}

const RasterTileCache::MarkerSegmentInfo *
RasterTileCache::FindMarkerSegment(uint32_t file_offset) const noexcept
{
  for (const auto &s : segments)
    if (s.file_offset >= file_offset)
      return &s;

  return nullptr;
}

void
RasterTileCache::FinishTileUpdate() noexcept
{
  /* permanently disable the requested tiles which are still not
     loaded, to prevent trying to reload them over and over in a busy
     loop */
  for (std::size_t i : request_tiles) {
    RasterTile &tile = tiles.GetLinear(i);
    if (tile.IsRequested() && !tile.IsLoaded())
      tile.Clear();
  }

  ++serial;
}

void
RasterTileCache::SaveCache(BufferedOutputStream &os) const
{
  if (!IsValid())
    throw std::runtime_error("Terrain invalid");

  assert(bounds.IsValid());

  /* save metadata */
  CacheHeader header;

  /* zero-fill all implicit padding bytes (to make valgrind happy) */
  memset(&header, 0, sizeof(header));

  header.version = CacheHeader::VERSION;
  header.size = size;
  header.tile_size = tile_size;
  header.n_tiles = {tiles.GetWidth(), tiles.GetHeight()};
  header.num_marker_segments = segments.size();
  header.bounds = bounds;

  os.Write(ReferenceAsBytes(header));
  os.Write(std::as_bytes(std::span{segments}));

  /* save tiles */
  unsigned i;
  for (i = 0; i < tiles.GetSize(); ++i) {
    const auto &tile = tiles.GetLinear(i);
    if (tile.IsDefined()) {
      os.Write(ReferenceAsBytes(i));
      tile.SaveCache(os);
    }
  }

  i = -1;
  os.Write(ReferenceAsBytes(i));

  /* save overview, then the finer step grid */
  size_t overview_size = overview.GetSize().Area();
  os.Write(std::as_bytes(std::span{overview.GetData(), overview_size}));

  size_t step_size = step.GetSize().Area();
  os.Write(std::as_bytes(std::span{step.GetData(), step_size}));
}

void
RasterTileCache::LoadCache(BufferedReader &r)
{
  Reset();

  /* load metadata */
  const auto header = r.ReadFullT<CacheHeader>();

  if (header.version != CacheHeader::VERSION ||
      header.size.x < 1024 || header.size.x > 1024 * 1024 ||
      header.size.y < 1024 || header.size.y > 1024 * 1024 ||
      header.tile_size.x < 16 || header.tile_size.x > 16 * 1024 ||
      header.tile_size.y < 16 || header.tile_size.y > 16 * 1024 ||
      header.n_tiles.x < 1 || header.n_tiles.x > 1024 ||
      header.n_tiles.y < 1 || header.n_tiles.y > 1024 ||
      header.num_marker_segments < 4 ||
      header.num_marker_segments > segments.capacity() ||
      header.bounds.IsEmpty())
    throw std::runtime_error("Malformed terrain cache header");

  if (!SetSize(header.size, header.tile_size, header.n_tiles) ||
      step.GetSize().Area() == 0)
    /* Cache files always store the step grid; refuse overview-only. */
    throw std::runtime_error("Terrain cache grids exceed size budget");
  bounds = header.bounds;
  if (!bounds.IsValid())
    throw std::runtime_error("Malformed terrain cache bounds");

  /* load segments */
  for (unsigned i = 0; i < header.num_marker_segments; ++i) {
    segments.append() = r.ReadFullT<MarkerSegmentInfo>();
  }

  /* load tiles */
  while (true) {
    const auto i = r.ReadFullT<unsigned>();

    if (i == (unsigned)-1)
      break;

    if (i >= tiles.GetSize())
      throw std::runtime_error("Bad tile index");

    tiles.GetLinear(i).LoadCache(r);
  }

  /* load overview, then the finer step grid */
  size_t overview_size = overview.GetSize().Area();
  r.ReadFull(std::as_writable_bytes(std::span{
        overview.GetData(),
        overview_size,
      }));

  size_t step_size = step.GetSize().Area();
  r.ReadFull(std::as_writable_bytes(std::span{
        step.GetData(),
        step_size,
      }));
}
