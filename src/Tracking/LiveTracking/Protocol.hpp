// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "SessionID.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

struct GeoPoint;

/**
 * Everything that the live tracking services of the "LiveTracking API
 * v2" family (LiveTrack24, Loctome) have in common: the data types,
 * the password token and the reply format.  The requests are the one
 * thing that differs; each service describes them in a #Service.
 */
namespace LiveTracking {

/** The vehicle is described by the application (profile 99). */
inline constexpr unsigned PROFILE = 99;

enum class VehicleType {
  PARAGLIDER = 1,
  FLEX_WING_FAI1 = 2,
  RIGID_WING_FAI5 = 4,
  GLIDER = 8,
  PARAMOTOR = 16,
  TRIKE = 32,
  POWERED_AIRCRAFT = 64,
  HOT_AIR_BALLOON = 128,

  WALK = 16385,
  RUN = 16386,
  BIKE = 16388,

  HIKE = 16400,
  CYCLE = 16401,
  MOUNTAIN_BIKE = 16402,
  MOTORCYCLE = 16403,

  WINDSURF = 16500,
  KITESURF = 16501,
  SAILING = 16502,

  SNOWBOARD = 16600,
  SKI = 16601,
  SNOWKITE = 16602,

  CAR = 17100,
  CAR_4X4 = 17101,
};

/** What every request says about the application. */
struct AppInfo {
  std::string_view key;
  std::string_view version;
  std::string_view device_id;
};

/** One tracking session; a new one per flight. */
struct Session {
  SessionID id = 0;
  UserID user = 0;

  /** MakeToken() with #id */
  std::string token;

  /** Sent by the services that identify the pilot by name, not by
      #user. */
  std::string username;

  /** 0 public, 1 private, 2 friends only */
  unsigned privacy = 0;

  constexpr bool IsDefined() const noexcept {
    return id != 0;
  }
};

/** Sent with the first packet of a session only. */
struct TrackInfo {
  VehicleType category;
  std::string_view vehicle_name;
  std::string_view device_model;
};

/**
 * The status of the pilot, sent with the trackEnd request ("prid" in
 * the protocol documentation).  These are also the meanings of the
 * buttons on the LiveTracker24 hardware trackers, which report the
 * same way: at the end of the track only.
 */
enum class TrackEndStatus : uint8_t {
  EVERYTHING_OK = 0,
  NEED_RETRIEVE = 1,
  HELP_NEEDED = 2,
  HELP_MAYBE_BROKEN = 3,
  HELP_SERIOUS_INJURY = 4,
};

struct Fix {
  std::chrono::system_clock::time_point time;
  const GeoPoint &location;

  /** whole metres MSL */
  int altitude;

  /** whole km/h, 0 if unknown */
  unsigned speed;

  /** whole degrees from north, 0 if unknown */
  unsigned course;
  unsigned vehicle_type;
};

/** A server reply: `<code>;<message>`, then optional data lines. */
struct Reply {
  unsigned code;
  std::string_view message;
  std::string_view data;

  constexpr bool IsOK() const noexcept {
    return code == 0;
  }

  /** Too many requests; the server blocks the pilot for a while. */
  constexpr bool IsRateLimited() const noexcept {
    return code == 14;
  }
};

/**
 * The password token of the protocol.  The password is lowercased
 * first, as the server does.
 */
std::string
MakeToken(std::string_view password, SessionID session,
          std::string_view app_secret);

[[gnu::pure]]
std::optional<Reply>
ParseReply(std::string_view body) noexcept;

/** Percent-encode everything except the RFC 3986 unreserved set. */
std::string
Escape(std::string_view src);

/**
 * What makes one service differ from the others.  The #Client and
 * the #Glue do everything else.
 *
 * The three request builders return a string; whether that is a path
 * or a form body depends on #post.
 */
struct Service {
  /** The name of the service in log and error messages. */
  std::string_view name;

  /**
   * GET services append the string built below to this URL; POST
   * services send it as an application/x-www-form-urlencoded body to
   * this URL.
   */
  std::string_view url;
  bool post;

  /** The login request, which returns the user id. */
  std::string (*login)(const AppInfo &app, std::string_view token,
                       std::string_view username);

  /** A track request; @p info only on packet 1. */
  std::string (*track)(const AppInfo &app, const Session &session,
                       unsigned packet_id, const Fix &fix,
                       const TrackInfo *info);

  /** The trackEnd request, after landing. */
  std::string (*track_end)(const AppInfo &app, const Session &session,
                           unsigned packet_id, TrackEndStatus status);

  /**
   * The application's key and secret.  The protocol sends the key and
   * hashes the secret into every token, and the secret ships inside
   * every build, so the pair identifies the application and cannot be
   * kept secret.
   */
  std::string_view app_key;
  std::string_view app_secret;

  /**
   * Require TLS certificate verification, even on platforms where
   * Curl::Setup() disables it.  Requests fail if the server cannot
   * be verified.
   */
  bool verify_tls = false;
  /**
   * Keep the tracking session open while on the ground.
   * Used by services which support continuous Hike And Fly tracking.
   */
  bool keep_tracking_on_ground = false;
};

} // namespace LiveTracking
