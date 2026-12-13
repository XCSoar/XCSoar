// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Layers.hpp"
#include "Geo/GeoBounds.hpp"

#include <boost/json/fwd.hpp>

#include <chrono>
#include <ctime>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/**
 * Parsers for the SkySight API v2 (https://skysight.io/api/v2).
 *
 * All of them throw std::runtime_error when the response does not
 * have the documented shape.
 */
namespace SkySight {

/**
 * The layers of `GET /layers`.  Entries that cannot be drawn as
 * Web Mercator XYZ tiles are left out.
 */
[[nodiscard]] std::vector<Layer>
ParseLayers(const boost::json::value &body);

/**
 * Make one layer with levels (see Layer::levels) of the layers that
 * are one forecast at different altitudes.  The server publishes
 * these as a layer each and tells them apart by their ids, such as
 * "wave-1000m" and "wave-2000m".
 *
 * @param prefix what the ids of these layers have before the
 * altitude, here "wave"; it becomes the id of the new layer, which
 * takes the place of the first of them
 * @param name the name of the new layer
 */
void
FoldLevelLayers(std::vector<Layer> &layers, std::string_view prefix,
                std::string_view name);

/** A daily product published for one forecast day. */
struct DailyForecast {
  std::string layer_id;

  /** 00:00 UTC of the forecast day. */
  time_t date = 0;

  /** Publication time. */
  time_t updated = 0;
};

/** What `GET /forecasts/latest` publishes for one UTC day. */
struct ForecastAvailability {
  /** Ordered by time. */
  std::vector<ForecastFrame> frames;

  std::vector<DailyForecast> daily;
};

[[nodiscard]] ForecastAvailability
ParseAvailability(const boost::json::value &body);

/**
 * Join the frames of several UTC days, ordered by time.  The most
 * recently published frame wins when a time occurs twice.
 */
[[nodiscard]] std::vector<ForecastFrame>
MergeFrames(std::span<const ForecastAvailability> days);

/**
 * The daily products of one layer across several UTC days, as
 * frames at 00:00 UTC of each forecast day, ordered by time.
 */
[[nodiscard]] std::vector<ForecastFrame>
MergeDailyFrames(std::span<const ForecastAvailability> days,
                 std::string_view layer_id);

/**
 * The reply to `POST /tiles/session`: signed tile URL templates
 * and how long they may be used.
 */
struct TileGrant {
  /** `{date}/{time}/{style}/{z}/{x}/{y}` forecast tiles. */
  std::string raster;

  /** `{date}/{style}/{z}/{x}/{y}` daily forecast tiles. */
  std::string raster_daily;

  /** `{z}/{x}/{y}?date={date}` satellite tiles. */
  std::string satellite;

  /** `{z}/{x}/{y}?date={date}` rain radar tiles. */
  std::string radar;

  /** Signed URL of the observation status document. */
  std::string satellite_status_url;

  /** Ask for a new grant from here on. */
  std::chrono::steady_clock::time_point renew_at{};

  /** The tile host refuses this grant from here on. */
  std::chrono::steady_clock::time_point expires_at{};

  [[nodiscard]] bool IsDefined() const noexcept {
    return !raster.empty();
  }

  [[nodiscard]] bool
  IsUsable(std::chrono::steady_clock::time_point now) const noexcept {
    return IsDefined() && now < expires_at;
  }

  [[nodiscard]] bool
  ShouldRenew(std::chrono::steady_clock::time_point now) const noexcept {
    return !IsDefined() || now >= renew_at;
  }
};

/**
 * @param now when the response arrived; the grant's lifetime is
 * counted from here, because the device clock may be wrong
 */
[[nodiscard]] TileGrant
ParseTileGrant(const boost::json::value &body,
               std::chrono::steady_clock::time_point now);

/** One satellite or radar source of the observation status. */
struct ObservationSource {
  bool radar = false;

  /** The latest published image. */
  time_t timestamp = 0;

  /** Seconds between two images. */
  unsigned interval = 0;

  GeoBounds bounds = GeoBounds::Invalid();
};

/** The sources that currently publish images. */
[[nodiscard]] std::vector<ObservationSource>
ParseObservationStatus(const boost::json::value &body);

/**
 * The source of this kind that covers #location; the one with the
 * latest image if several do.
 *
 * @return nullptr if no source covers the location
 */
[[nodiscard]] const ObservationSource *
FindObservationSource(std::span<const ObservationSource> sources,
                      bool radar, const GeoPoint &location) noexcept;

/** The reply to `GET /account/status`. */
struct AccountStatus {
  enum class State : uint8_t {
    UNKNOWN,
    ACTIVE,
    TRIAL,
    EXPIRED,
  };

  State state = State::UNKNOWN;

  /** May this account load forecasts now? */
  bool has_access = false;

  /** When the subscription or trial ends; 0 if not recorded. */
  time_t expires = 0;
};

[[nodiscard]] AccountStatus
ParseAccountStatus(const boost::json::value &body);

/**
 * The `code` of an `application/problem+json` error body, e.g.
 * "invalid_token" or "insufficient_scope".  Empty when the body
 * is not that shape.
 */
[[nodiscard]] std::string
ParseProblemCode(std::string_view body) noexcept;

} // namespace SkySight
