// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SkySightCache.hpp"
#include "Tiles.hpp"

#include "Interface.hpp"
#include "io/FileReader.hxx"
#include "system/FileUtil.hpp"

#if defined(__linux__) && defined(USE_POLL_EVENT) && !defined(KOBO)
#include "lib/dbus/Connection.hxx"
#include "lib/dbus/TimeDate.hxx"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <string_view>

namespace {

/** How long a tile is kept after the time it is valid for. */
constexpr time_t TILE_RETENTION = 12 * 60 * 60;

/**
 * A daily forecast is valid for a whole calendar day, and the
 * pilot's day ends up to twelve hours after the UTC day.
 */
constexpr time_t DAILY_TILE_RETENTION = 48 * 60 * 60;

/** A download that was interrupted leaves its temporary file. */
constexpr auto TEMPORARY_FILE_RETENTION = std::chrono::hours{6};

constexpr auto AVAILABILITY_RETENTION = std::chrono::hours{72};

[[nodiscard]] bool
IsGpsTimeValidForForecastCleanup() noexcept
{
  const auto &basic = CommonInterface::Basic();
  return basic.gps.real && basic.time_available &&
    basic.date_time_utc.IsDatePlausible();
}

#if defined(__linux__) && defined(USE_POLL_EVENT) && !defined(KOBO)
[[nodiscard]] bool
HasNtpSynchronizedSystemTimeForForecastCleanup() noexcept
{
  try {
    auto connection = ODBus::Connection::GetSystem();
    return TimeDate::IsNTPSynchronized(connection);
  } catch (...) {
    return false;
  }
}
#endif

class CleanupVisitor final : public File::Visitor {
  const bool trusted_time;
  const std::chrono::system_clock::time_point now;

public:
  explicit CleanupVisitor(bool _trusted_time) noexcept
    :trusted_time(_trusted_time),
     now(std::chrono::system_clock::now()) {}

  void Visit(Path full_path, Path filename) override {
    const std::string_view name{filename.c_str()};

    if (name.ends_with(".tmp")) {
      /* may be a download in progress */
      DeleteIfOlderThan(full_path, TEMPORARY_FILE_RETENTION);
      return;
    }

    if (name == SkySightCache::THROTTLE_CACHE_FILENAME ||
        name == SkySightCache::LAYERS_CACHE_FILENAME)
      return;

    if (name.starts_with(SkySightCache::AVAILABILITY_CACHE_PREFIX) &&
        name.ends_with(SkySightCache::AVAILABILITY_CACHE_SUFFIX)) {
      DeleteIfOlderThan(full_path, AVAILABILITY_RETENTION);
      return;
    }

    const auto tile = SkySight::ParseTileFileName(name);
    if (!tile) {
      /* written for the old API: its forecasts and tiles cannot be
         displayed any more, and its metadata describes other
         layers */
      File::Delete(full_path);
      return;
    }

    if (!trusted_time)
      /* a clock that is off by a day would delete everything the
         pilot has preloaded */
      return;

    const time_t retention = tile->kind == SkySight::TileKind::DAILY
      ? DAILY_TILE_RETENTION
      : TILE_RETENTION;
    if (tile->time + retention <
        std::chrono::system_clock::to_time_t(now))
      File::Delete(full_path);
  }

private:
  void DeleteIfOlderThan(Path path,
                         std::chrono::system_clock::duration age) noexcept {
    if (File::GetLastModification(path) < now - age)
      File::Delete(path);
  }
};

} // namespace

namespace SkySightCache {

Usage
GetUsage(Path directory) noexcept
{
  struct Visitor final : Directory::DirEntryVisitor {
    Usage usage;

    void Visit(Path path, [[maybe_unused]] Path filename,
               bool is_directory) noexcept override {
      if (is_directory)
        return;

      usage.bytes += File::GetSize(path);
      ++usage.files;
    }
  } visitor;

  Directory::VisitDirectoriesAndFiles(directory, visitor);
  return visitor.usage;
}

Usage
ClearDownloadedData(Path directory) noexcept
{
  struct Visitor final : Directory::DirEntryVisitor {
    Usage deleted;

    void Visit(Path path, Path filename,
               bool is_directory) noexcept override {
      if (is_directory ||
          std::string_view{filename.c_str()}.ends_with(".cache"))
        return;

      const uint64_t size = File::GetSize(path);
      if (File::Delete(path)) {
        deleted.bytes += size;
        ++deleted.files;
      }
    }
  } visitor;

  Directory::VisitDirectoriesAndFiles(directory, visitor);
  return visitor.deleted;
}

std::map<TileKey, time_t>
FindSupersededTiles(Path directory, SkySight::TileKind kind,
                    std::string_view layer_id, unsigned revision,
                    time_t time, time_t updated) noexcept
{
  struct Visitor final : File::Visitor {
    const SkySight::TileKind kind;
    const std::string_view layer_id;
    const unsigned revision;
    const time_t time, updated;
    std::map<TileKey, time_t> publications;

    Visitor(SkySight::TileKind _kind, std::string_view _layer_id,
            unsigned _revision, time_t _time, time_t _updated) noexcept
      :kind(_kind), layer_id(_layer_id), revision(_revision),
       time(_time), updated(_updated) {}

    void Visit([[maybe_unused]] Path path, Path filename) override {
      const auto info = SkySight::ParseTileFileName(filename.c_str());
      if (!info || info->kind != kind || info->time != time ||
          info->updated == updated || info->revision != revision ||
          info->layer_id != layer_id)
        return;

      auto &newest = publications[TileKey{
        info->tile.zoom, info->tile.x, info->tile.y}];
      newest = std::max(newest, info->updated);
    }
  } visitor{kind, layer_id, revision, time, updated};

  try {
    Directory::VisitFiles(directory, visitor);
  } catch (...) {
  }

  return std::move(visitor.publications);
}

bool
IsTileImage(Path path) noexcept
{
  try {
    FileReader reader{path};
    std::array<std::byte, SkySight::TILE_IMAGE_HEADER_SIZE> header;
    const auto n = reader.Read(header);
    return SkySight::IsTileImage(std::span{header}.first(n),
                                 reader.GetSize());
  } catch (...) {
    return false;
  }
}

/**
 * Returns true only when GPS time is valid or the supported host reports NTP
 * synchronization, allowing age-based forecast cleanup to be trusted.
 */
bool
IsTrustedTimeAvailableForCleanup() noexcept
{
  if (IsGpsTimeValidForForecastCleanup())
    return true;

#if defined(__linux__) && defined(USE_POLL_EVENT) && !defined(KOBO)
  return HasNtpSynchronizedSystemTimeForForecastCleanup();
#else
  return false;
#endif
}

bool
Cleanup(Path directory) noexcept
{
  const bool trusted_time = IsTrustedTimeAvailableForCleanup();

  try {
    CleanupVisitor visitor{trusted_time};
    Directory::VisitFiles(directory, visitor);
  } catch (...) {
  }

  return trusted_time;
}

} // namespace SkySightCache
