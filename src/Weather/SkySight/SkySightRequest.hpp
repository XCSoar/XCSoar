// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Account.hpp"
#include "Parse.hpp"
#include "Tiles.hpp"
#include "Geo/GeoPoint.hpp"
#include "co/Task.hxx"
#include "system/Path.hpp"
#include "ui/event/CoInjectFunction.hpp"
#include "SkySightRequestPolicy.hpp"

#include <boost/json.hpp>

#include <cstdint>
#include <ctime>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>

class CurlGlobal;
class SkySightAPI;

/**
 * All network traffic of the SkySight client: the OAuth token, the
 * JSON API, the tile grant and the tile downloads.  Everything runs
 * in the main thread.
 */
class SkySightRequest final {
public:
  /** The answer to a request whose HTTP status is not an exception. */
  struct Response {
    unsigned status = 0;

    /** From "Retry-After"; 0 if the server did not say. */
    time_t retry_at = 0;

    std::string body;
  };

  /**
   * A tile to download.  It carries no URL: that is signed with the
   * tile grant of the moment the download starts.
   */
  struct TileRequest {
    /** The cache file, which also identifies the request. */
    AllocatedPath path;

    SkySight::TileKind kind;
    std::string layer_id;

    /** See SkySight::MakeTileUrl(). */
    time_t time;

    GeoBitmap::TileData tile;
  };

  /** What a tile is wanted for. */
  enum class TilePurpose : uint8_t {
    /** The map as it is now.  These tiles are downloaded first. */
    VIEW,

    /**
     * What the pilot is likely to look at next, such as the forecast
     * steps before and after the one on the map.  These tiles come
     * after those for the map and before a preload.
     */
    NEIGHBOUR,

    /** A flight without a network. */
    PRELOAD,
  };

  /** What DownloadTile() has done with a tile. */
  enum class TileResult : uint8_t {
    /** It is now on its way for this purpose, and was not before. */
    QUEUED,

    /** It was on its way for this purpose already. */
    WANTED,

    /**
     * It is not downloaded: there is no account to do it with, the
     * server has asked for a pause, or an earlier attempt has failed
     * and is not to be repeated yet, or ever.
     */
    REFUSED,
  };

  /** What is queued or on its way for one layer. */
  struct PendingDownloads {
    /** Tiles for the map. */
    unsigned view = 0;

    /** The forecast steps that tiles are being preloaded for. */
    std::set<time_t> preload_steps;
  };

private:
  struct QueuedTile : TileRequest {
    std::string key;
    time_t ready_at = 0;

    /** Wanted for TilePurpose::VIEW? */
    bool view = false;

    /** Wanted for TilePurpose::NEIGHBOUR? */
    bool neighbour = false;

    /** Wanted for TilePurpose::PRELOAD? */
    bool preload = false;

    explicit QueuedTile(TileRequest &&request) noexcept
      :TileRequest(std::move(request)), key(path.c_str()) {}

    [[nodiscard]] bool &Wanted(TilePurpose purpose) noexcept {
      switch (purpose) {
      case TilePurpose::VIEW:
        return view;

      case TilePurpose::NEIGHBOUR:
        return neighbour;

      case TilePurpose::PRELOAD:
        break;
      }

      return preload;
    }

    /**
     * @return false if the tile was wanted for this already
     */
    bool Want(TilePurpose purpose) noexcept {
      return !std::exchange(Wanted(purpose), true);
    }

    /**
     * @return false if the tile is not wanted for anything else
     */
    bool Unwant(TilePurpose purpose) noexcept {
      Wanted(purpose) = false;
      return view || neighbour || preload;
    }
  };

  struct TileJob final : QueuedTile {
    UI::CoInjectFunction<unsigned> function;

    /** Which grant signed the URL; see #grant_serial. */
    unsigned grant_serial;

    bool finished = false;

    TileJob(EventLoop &event_loop, QueuedTile &&tile,
            unsigned _grant_serial) noexcept
      :QueuedTile(std::move(tile)), function(event_loop),
       grant_serial(_grant_serial) {}
  };

  /**
   * The tile host is a CDN, which is built for a browser's parallel
   * requests.  Four is what a browser's map client would use on one
   * HTTP/1.1 connection group.
   */
  static constexpr unsigned MAX_ACTIVE_DOWNLOADS = 4;

  /**
   * Of these, how many may fetch what the map is not waiting for?
   * The rest is room for the tiles it will ask for.
   */
  static constexpr unsigned MAX_ACTIVE_PRELOADS = 2;

  /**
   * Give up on a preload after this many failures in a row which
   * were not the fault of the tile: without a network, it would
   * never end.
   */
  static constexpr unsigned MAX_PRELOAD_FAILURES = 5;

  static constexpr time_t REFRESH_MIN_INTERVAL = 30;
  static constexpr time_t GRANT_MIN_INTERVAL = 30;
  static constexpr time_t AVAILABILITY_RETRY_SECONDS = 30;

  /**
   * How long to leave the API alone after it has refused this
   * account (HTTP 403).  An account without a subscription is asked
   * about again this often.
   */
  static constexpr time_t FORBIDDEN_RETRY_SECONDS = 5 * 60;

  /**
   * An access token that was just issued and is refused this often
   * will not get better by refreshing it again.
   */
  static constexpr unsigned MAX_UNAUTHORIZED = 3;

  SkySightAPI &api;
  CurlGlobal &curl;
  const AllocatedPath cache_path;

  SkySight::AccountToken account;

  /**
   * Never cancelled before shutdown: the server may already have
   * consumed the refresh token, and then its answer is the only copy
   * of the replacement.
   */
  UI::CoInjectFunction<Response> refresh_job;

  /**
   * Revokes tokens that arrived for a connection the pilot has
   * ended meanwhile; see OnRefreshResponse().
   */
  UI::CoInjectFunction<bool> revoke_job;
  UI::CoInjectFunction<boost::json::value> layers_job;
  UI::CoInjectFunction<boost::json::value> availability_job;
  UI::CoInjectFunction<boost::json::value> grant_job;
  UI::CoInjectFunction<boost::json::value> observations_job;
  UI::CoInjectFunction<boost::json::value> account_job;
  bool refresh_running = false;
  bool layers_running = false;
  bool availability_running = false;
  bool grant_running = false;
  bool observations_running = false;
  bool account_running = false;

  /** The refresh token that #refresh_job is spending. */
  std::string refresh_token_at_start;

  SkySight::TileGrant grant;

  /** Counts the grants, to tell which one a failed tile used. */
  unsigned grant_serial = 0;

  SkySight::AccountStatus account_status;

  std::map<std::string, std::unique_ptr<TileJob>> tile_jobs;
  std::deque<QueuedTile> pending_tiles;

  /** The keys in #pending_tiles. */
  std::set<std::string, std::less<>> pending_keys;
  SkySight::AuthenticationFailurePolicy authentication_failures;
  SkySight::RequestFailurePolicy download_failures;
  SkySight::ThrottleFallbackPolicy throttle_fallback;
  SkySight::InteractiveRequestPacer interactive_request_pacer;
  /** Every tile the map asked for, to forget its failures with it. */
  std::set<std::string, std::less<>> tile_keys;
  /** The same for the tiles asked for with TilePurpose::NEIGHBOUR. */
  std::set<std::string, std::less<>> neighbour_keys;
  std::map<std::string, unsigned> tile_http_error_count;
  time_t availability_day = 0;
  time_t availability_retry_at = 0;
  time_t last_refresh_request = 0;
  time_t last_grant_request = 0;
  time_t forbidden_until = 0;
  time_t throttle_until = 0;
  time_t last_throttle_notice = 0;
  unsigned unauthorized_count = 0;

  /** See #MAX_PRELOAD_FAILURES. */
  unsigned preload_failures = 0;

  /** No preload download starts before this. */
  time_t preload_resume_at = 0;

  /**
   * Holds back the tiles asked for with TilePurpose::NEIGHBOUR only:
   * without a network, each of them would be tried again and again.
   */
  SkySight::BackgroundDownloadPacer neighbour_pacer;

  /** The token lacks a scope this client needs. */
  bool scope_rejected = false;

  /** RequestAccountStatus() has yet to get its request started. */
  bool account_status_wanted = false;

  bool throttle_resume_notification_pending = false;
  bool shutting_down = false;

public:
  SkySightRequest(SkySightAPI &_api, CurlGlobal &_curl,
                  Path _cache_path) noexcept;
  ~SkySightRequest() noexcept;

  /**
   * Tell SkySight to forget the tokens of this device (RFC 7009).
   * Throws if the server could not be reached or has refused.
   */
  [[nodiscard]] static Co::Task<bool>
  RevokeAccount(CurlGlobal &curl, SkySight::AccountToken account);

  /** Cancel inject tasks and refuse new work before UI/curl teardown. */
  void BeginShutdown() noexcept;

  [[nodiscard]]
  bool IsShuttingDown() const noexcept {
    return shutting_down;
  }

  /**
   * Take the account from the profile again, after the pilot has
   * connected or disconnected.
   */
  void Configure() noexcept;

  [[nodiscard]] bool IsConnected() const noexcept;

  /**
   * Has the server turned the stored tokens down for good?  Only
   * connecting again helps.
   */
  [[nodiscard]] bool NeedsReconnect() const noexcept {
    return scope_rejected ||
      authentication_failures.GetRejectedStatus() != 0;
  }

  /** What the server last said; UNKNOWN before it was asked. */
  [[nodiscard]] const SkySight::AccountStatus &
  GetAccountStatus() const noexcept {
    return account_status;
  }

  bool IsThrottled() const noexcept {
    return std::time(nullptr) < throttle_until;
  }

  time_t GetThrottleRemainingSeconds() const noexcept {
    const auto now = std::time(nullptr);
    return throttle_until > now ? throttle_until - now : 0;
  }

  time_t GetAvailabilityRetryRemainingSeconds() const noexcept {
    const auto now = std::time(nullptr);
    return availability_retry_at > now ? availability_retry_at - now : 0;
  }

  /** Pump deferred downloads and report when a throttle pause has ended. */
  bool Poll() noexcept;

  /**
   * Have a tile downloaded for @p purpose.  A preloaded tile that
   * this method has queued is reported to
   * SkySightAPI::OnPreloadTileFinished() or covered by
   * SkySightAPI::OnPreloadAborted().
   */
  TileResult DownloadTile(TileRequest &&request, TilePurpose purpose);

  /** Forget the tiles the map has asked for. */
  void CancelTileDownloads() noexcept;

  /** Forget the tiles that were to be preloaded. */
  void CancelPreload() noexcept;

  /**
   * Forget the tiles the map has asked for that are not in
   * @p desired_keys, which are cache file paths.
   */
  void ReconcileTileDownloads(
    const std::set<std::string, std::less<>> &desired_keys) noexcept;

  /**
   * Forget the tiles asked for with TilePurpose::NEIGHBOUR that are
   * not in @p desired_keys, which are cache file paths.
   */
  void ReconcileNeighbourTiles(
    const std::set<std::string, std::less<>> &desired_keys) noexcept;

  [[nodiscard]] bool HasPendingTileDownloads() const noexcept;

  /** What is queued or on its way, by layer id. */
  [[nodiscard]] std::map<std::string, PendingDownloads, std::less<>>
  CountPendingDownloads() const;

  bool RequestLayers();

  /**
   * @param day 00:00 UTC of the day to ask about
   */
  bool RequestAvailability(GeoPoint location, time_t day);

  bool RequestObservationStatus();

  /**
   * Ask the server about the subscription; SkySightAPI::OnAccountStatus()
   * is called with the answer.
   */
  void RequestAccountStatus() noexcept;

private:
  void CancelAll() noexcept;

  /**
   * @return true if #account has an access token that may be sent
   * now; false while a new one is on its way or cannot be had
   */
  [[nodiscard]] bool EnsureAccessToken();
  bool StartRefresh();
  void OnRefreshResponse(Response response) noexcept;
  void OnRefreshError(std::exception_ptr error) noexcept;
  void InvalidateAccessToken(std::string_view token) noexcept;

  /**
   * @return true if #grant can sign a tile URL now; false while a
   * new one is on its way or cannot be had
   */
  [[nodiscard]] bool EnsureGrant();
  void OnGrant(boost::json::value value) noexcept;

  void PollAccountStatus() noexcept;

  void CleanupFinishedJobs();

  /** Cancel what Unwant() says nobody wants any more. */
  void UnwantTiles(TilePurpose purpose,
                   const std::set<std::string, std::less<>> *keep) noexcept;

  [[nodiscard]] QueuedTile *FindQueued(std::string_view key) noexcept;
  bool RequeueTileJob(TileJob &job, time_t ready_at) noexcept;

  /**
   * A tile that was to be preloaded is done with, one way or the
   * other.
   */
  void FinishPreloadTile(QueuedTile &tile, bool success) noexcept;

  /**
   * Something that no tile is to blame for has kept a preload
   * download from succeeding.
   */
  void OnPreloadTrouble() noexcept;
  void PumpQueue();
  void TryPumpQueue() noexcept;

  /**
   * Shared gate + start for requests to the JSON API.
   *
   * @param post POST without a body instead of GET
   * @param on_error called after the common handling
   */
  bool StartApiRequest(
    bool &running,
    UI::CoInjectFunction<boost::json::value> &job,
    std::string url, bool post, const char *context,
    std::function<void(boost::json::value)> on_success,
    std::function<void(std::exception_ptr)> on_error = {});

  /**
   * @param token the access token the failed request was sent with
   * @param account_request was it the account status that failed?
   */
  void HandleApiError(std::exception_ptr error, std::string_view token,
                      const char *context, bool account_request) noexcept;

  void OnTileSuccess(const std::string &key, unsigned status) noexcept;
  void OnTileError(const std::string &key,
                   std::exception_ptr error) noexcept;
  /**
   * @param status the HTTP status, or 0 if the grant has no URL
   * template for this tile
   */
  void LogTileHttpError(std::string_view layer_id,
                        unsigned status) noexcept;
  void Throttle(time_t retry_at) noexcept;
  void LogThrottleNotice(bool server_retry_after) noexcept;
  AllocatedPath GetThrottleCachePath() const noexcept;
  void LoadThrottleState() noexcept;
  void StoreThrottleState() noexcept;
  void ClearThrottleState() noexcept;
  void SetThrottleUntil(time_t value) noexcept;
};
