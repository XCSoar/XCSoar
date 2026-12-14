// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Tiles.hpp"
#include "Layers.hpp"
#include "Parse.hpp"
#include "time/BrokenDateTime.hpp"

#include <fmt/format.h>

#include <charconv>

using std::string_view_literals::operator""sv;

namespace SkySight {
namespace {

constexpr std::string_view FORECAST_PREFIX = "fc_";
constexpr std::string_view DAILY_PREFIX = "fd_";
constexpr std::string_view OBSERVATION_PREFIX = "ob_";

constexpr std::string_view FORECAST_SUFFIX = ".webp";

/* satellite images are JPEG or WebP; the decoder looks at the
   content, not at the suffix */
constexpr std::string_view OBSERVATION_SUFFIX = ".img";

/** "YYYYMMDDHHMM" */
constexpr std::size_t STAMP_LENGTH = 12;

void
AppendEscaped(std::string &out, std::string_view value)
{
  static constexpr char hex[] = "0123456789ABCDEF";

  for (const unsigned char ch : value) {
    const bool unreserved = (ch >= 'a' && ch <= 'z') ||
      (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
      ch == '-' || ch == '.' || ch == '_' || ch == '~';
    if (unreserved) {
      out.push_back(char(ch));
    } else {
      out.push_back('%');
      out.push_back(hex[ch >> 4]);
      out.push_back(hex[ch & 0x0f]);
    }
  }
}

struct TemplateValues {
  std::string_view style;
  std::string date, time, z, x, y;

  /** @return false if there is no such placeholder */
  bool Append(std::string &out, std::string_view name) const {
    if (name == "style"sv)
      AppendEscaped(out, style);
    else if (name == "date"sv)
      AppendEscaped(out, date);
    else if (name == "time"sv)
      AppendEscaped(out, time);
    else if (name == "z"sv)
      AppendEscaped(out, z);
    else if (name == "x"sv)
      AppendEscaped(out, x);
    else if (name == "y"sv)
      AppendEscaped(out, y);
    else
      return false;

    return true;
  }
};

std::string
Expand(std::string_view tmpl, const TemplateValues &values)
{
  std::string url;
  url.reserve(tmpl.size() + 32);

  while (true) {
    const auto open = tmpl.find('{');
    if (open == tmpl.npos)
      break;

    const auto close = tmpl.find('}', open);
    if (close == tmpl.npos)
      return {};

    url.append(tmpl.substr(0, open));
    if (!values.Append(url, tmpl.substr(open + 1, close - open - 1)))
      return {};

    tmpl.remove_prefix(close + 1);
  }

  url.append(tmpl);
  return url;
}

template<typename T>
bool
ParseNumber(std::string_view text, T &value) noexcept
{
  const auto *const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  return result.ec == std::errc{} && result.ptr == end;
}

/** Cut the number before the first '_' off @p text. */
template<typename T>
bool
ParseFirstField(std::string_view &text, T &value) noexcept
{
  const auto end = text.find('_');
  if (end == text.npos || !ParseNumber(text.substr(0, end), value))
    return false;

  text.remove_prefix(end + 1);
  return true;
}

/** Cut the number after the last '_' off @p text. */
template<typename T>
bool
ParseLastField(std::string_view &text, T &value) noexcept
{
  const auto start = text.rfind('_');
  if (start == text.npos || !ParseNumber(text.substr(start + 1), value))
    return false;

  text.remove_suffix(text.size() - start);
  return true;
}

time_t
ParseStamp(std::string_view text) noexcept
{
  unsigned year, month, day, hour, minute;
  if (text.size() != STAMP_LENGTH ||
      !ParseNumber(text.substr(0, 4), year) ||
      !ParseNumber(text.substr(4, 2), month) ||
      !ParseNumber(text.substr(6, 2), day) ||
      !ParseNumber(text.substr(8, 2), hour) ||
      !ParseNumber(text.substr(10, 2), minute))
    return 0;

  const BrokenDateTime date_time(year, month, day, hour, minute);
  if (!date_time.IsPlausible())
    return 0;

  return std::chrono::system_clock::to_time_t(date_time.ToTimePoint());
}

} // namespace

TileKind
GetTileKind(const Layer &layer) noexcept
{
  if (layer.SupportsLiveTiles())
    return layer.id == "rain"sv ? TileKind::RADAR : TileKind::SATELLITE;

  return layer.daily ? TileKind::DAILY : TileKind::FORECAST;
}

std::string
MakeTileUrl(const TileGrant &grant, TileKind kind,
            std::string_view layer_id, time_t time,
            const GeoBitmap::TileData &tile)
{
  const auto t = BrokenDateTime::FromUnixTime(time);

  TemplateValues values;
  values.style = layer_id;
  values.z = fmt::format("{}", tile.zoom);
  values.x = fmt::format("{}", tile.x);
  values.y = fmt::format("{}", tile.y);

  switch (kind) {
  case TileKind::FORECAST:
    values.date = fmt::format("{:04}{:02}{:02}", t.year, t.month, t.day);
    values.time = fmt::format("{:02}{:02}", t.hour, t.minute);
    return Expand(grant.raster, values);

  case TileKind::DAILY:
    values.date = fmt::format("{:04}{:02}{:02}", t.year, t.month, t.day);
    return Expand(grant.raster_daily, values);

  case TileKind::SATELLITE:
  case TileKind::RADAR:
    values.date = fmt::format("{:04}/{:02}/{:02}/{:02}{:02}",
                              t.year, t.month, t.day, t.hour, t.minute);
    return Expand(kind == TileKind::RADAR
                  ? grant.radar
                  : grant.satellite,
                  values);
  }

  return {};
}

std::string
MakeTileFileName(TileKind kind, std::string_view layer_id,
                 unsigned revision, time_t time, time_t updated,
                 const GeoBitmap::TileData &tile)
{
  const auto t = BrokenDateTime::FromUnixTime(time);
  const auto stamp = fmt::format("{:04}{:02}{:02}{:02}{:02}",
                                 t.year, t.month, t.day, t.hour, t.minute);

  switch (kind) {
  case TileKind::FORECAST:
  case TileKind::DAILY:
    return fmt::format("{}{}_{}_{}_{}_{}_{}_{}{}",
                       kind == TileKind::DAILY
                       ? DAILY_PREFIX
                       : FORECAST_PREFIX,
                       stamp, int64_t(updated), revision, layer_id,
                       tile.zoom, tile.x, tile.y, FORECAST_SUFFIX);

  case TileKind::SATELLITE:
  case TileKind::RADAR:
    break;
  }

  return fmt::format("{}{}_{}_{}_{}_{}{}", OBSERVATION_PREFIX, stamp,
                     layer_id, tile.zoom, tile.x, tile.y,
                     OBSERVATION_SUFFIX);
}

std::optional<TileFileInfo>
ParseTileFileName(std::string_view name) noexcept
{
  TileFileInfo info{};
  bool forecast = true;

  if (name.starts_with(FORECAST_PREFIX)) {
    info.kind = TileKind::FORECAST;
    name.remove_prefix(FORECAST_PREFIX.size());
  } else if (name.starts_with(DAILY_PREFIX)) {
    info.kind = TileKind::DAILY;
    name.remove_prefix(DAILY_PREFIX.size());
  } else if (name.starts_with(OBSERVATION_PREFIX)) {
    /* the name does not tell satellite from radar */
    info.kind = TileKind::SATELLITE;
    forecast = false;
    name.remove_prefix(OBSERVATION_PREFIX.size());
  } else
    return std::nullopt;

  if (name.size() <= STAMP_LENGTH || name[STAMP_LENGTH] != '_')
    return std::nullopt;

  info.time = ParseStamp(name.substr(0, STAMP_LENGTH));
  if (info.time <= 0)
    return std::nullopt;

  name.remove_prefix(STAMP_LENGTH + 1);

  const auto suffix = forecast ? FORECAST_SUFFIX : OBSERVATION_SUFFIX;
  if (!name.ends_with(suffix))
    return std::nullopt;

  name.remove_suffix(suffix.size());

  if (forecast) {
    int64_t updated;
    if (!ParseFirstField(name, updated) ||
        !ParseFirstField(name, info.revision))
      return std::nullopt;

    info.updated = time_t(updated);
  }

  /* the name of a layer may contain a '_', so the tile is read from
     the end */
  if (!ParseLastField(name, info.tile.y) ||
      !ParseLastField(name, info.tile.x) ||
      !ParseLastField(name, info.tile.zoom) ||
      !info.tile.IsValid() || name.empty())
    return std::nullopt;

  info.layer_id = name;
  return info;
}

bool
IsTileImage(std::span<const std::byte> header, uint64_t size) noexcept
{
  const auto has = [header](std::size_t offset,
                            std::string_view magic) noexcept {
    return header.size() >= offset + magic.size() &&
      std::equal(magic.begin(), magic.end(), header.begin() + offset,
                 [](char a, std::byte b) noexcept {
                   return std::byte(a) == b;
                 });
  };

  if (has(0, "\xff\xd8\xff"sv) || has(0, "\x89PNG\r\n\x1a\n"sv))
    /* JPEG and PNG do not say how long they are */
    return true;

  if (!has(0, "RIFF"sv) || !has(8, "WEBP"sv))
    return false;

  /* the length of what follows these four bytes, least significant
     byte first */
  uint64_t length = 0;
  for (unsigned i = 0; i < 4; ++i)
    length |= uint64_t(std::to_integer<uint8_t>(header[4 + i])) << (8 * i);

  return size >= length + 8;
}

} // namespace SkySight
