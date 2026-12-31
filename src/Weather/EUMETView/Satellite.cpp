// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Satellite.hpp"
#include "net/http/CoDownloadToFile.hpp"
#include "co/Task.hxx"
#include "io/FileMapping.hpp"
#include "time/BrokenDateTime.hpp"
#include "LocalPath.hpp"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <string_view>

Co::Task<AllocatedPath>
EUMETView::DownloadTile(int layer_index, const GeoBitmap::TileData &tile,
                        const BrokenDateTime &frame_time,
                        CurlGlobal &curl, ProgressListener &progress)
{
  const auto &layer = GetLayer(layer_index);
  const auto url = MakeTileURL(layer, tile, frame_time);
  if (url.empty())
    throw std::runtime_error("No tile to fetch");

  const auto cache = MakeCacheDirectory("eumetview");

  /* One file per layer and tile.  The page overlay keeps the frame
     metadata and reuses the file only when that metadata matches; a new
     frame replaces it, so the cache does not grow with time. */
  const auto filename = FormatTileCacheFilename(layer_index, tile);
  auto path = AllocatedPath::Build(cache, filename.c_str());

  {
    const auto ignored_response = co_await
      Net::CoDownloadToFile(curl, url.c_str(), nullptr, nullptr,
                            path, nullptr, progress);
  }

  /* EUMETView reports its errors as a WMS ServiceExceptionReport
     carried in an ordinary "200 OK", so the file we just wrote may
     well be XML.  Catch that here, where the message can still be
     read, rather than letting it fail namelessly in the bitmap
     loader. */
  {
    const FileMapping mapping{path};
    const std::span<const std::byte> data{mapping};

    if (!IsPNG(data)) {
      const std::string_view text{(const char *)data.data(),
                                  std::min(data.size(), std::size_t(4096))};

      if (auto message = ExtractServiceException(text); !message.empty()) {
        /* the frame asked for is not on the server; the caller steps
           back a cadence and tries the one before it */
        if (text.find("InvalidDimensionValue") != text.npos)
          throw MissingFrame(std::move(message));

        throw std::runtime_error(std::move(message));
      }

      throw std::runtime_error("The server did not return an image");
    }
  }

  co_return std::move(path);
}
