// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "SkySightRequest.hpp"
#include "Auth.hpp"
#include "SkySightCache.hpp"
#include "SkySightLimits.hpp"
#include "SkySightAPI.hpp"
#include "co/Task.hxx"
#include "io/FileOutputStream.hxx"
#include "io/StringOutputStream.hxx"
#include "io/FileLineReader.hpp"
#include "lib/curl/CoStreamRequest.hxx"
#include "lib/curl/Easy.hxx"
#include "lib/curl/Error.hxx"
#include "lib/curl/Setup.hxx"
#include "lib/curl/Slist.hxx"
#include "lib/fmt/ToBuffer.hxx"
#include "lib/fmt/RuntimeError.hxx"
#include "lib/curl/Global.hxx"
#include "net/client/auth/DeviceFlow.hpp"
#include "time/BrokenDateTime.hpp"
#include "time/SystemClock.hxx"
#include "LogFile.hpp"
#include "system/FileUtil.hpp"

#include <boost/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <span>
#include <utility>

/* Nothing in this file may log a URL, a token or a response body:
   the access token, the refresh token and the signed query of a tile
   URL are all credentials. */

namespace {

[[nodiscard]] bool
IsHostResolutionFailure(std::exception_ptr error) noexcept
{
  if (error == nullptr)
    return false;

  try {
    std::rethrow_exception(error);
  } catch (const std::system_error &e) {
    return e.code().category() == Curl::error_category &&
      e.code().value() == CURLE_COULDNT_RESOLVE_HOST;
  } catch (...) {
    return false;
  }
}

class LimitedOutputStream final : public OutputStream {
  OutputStream &destination;
  std::size_t remaining;

public:
  LimitedOutputStream(OutputStream &_destination, std::size_t maximum) noexcept
    :destination(_destination), remaining(maximum) {}

  void Write(std::span<const std::byte> source) override {
    if (source.size() > remaining)
      throw SkySight::ResourceLimitError(
        "SkySight response exceeds its size limit");

    destination.Write(source);
    remaining -= source.size();
  }
};

/** Keeps the first bytes of a tile for SkySight::IsTileImage(). */
class TileHeaderStream final : public OutputStream {
  OutputStream &destination;
  std::array<std::byte, SkySight::TILE_IMAGE_HEADER_SIZE> header;
  std::size_t header_size = 0;

public:
  explicit TileHeaderStream(OutputStream &_destination) noexcept
    :destination(_destination) {}

  [[nodiscard]] std::span<const std::byte> GetHeader() const noexcept {
    return std::span{header}.first(header_size);
  }

  void Write(std::span<const std::byte> source) override {
    const auto n = std::min(source.size(), header.size() - header_size);
    std::copy_n(source.begin(), n, header.begin() + header_size);
    header_size += n;
    destination.Write(source);
  }
};

void
ConfigureSkySightTransfer(CurlEasy &easy, long timeout_seconds)
{
  easy.SetTimeout(timeout_seconds);
  easy.SetOption(CURLOPT_LOW_SPEED_LIMIT, 128L);
  easy.SetOption(CURLOPT_LOW_SPEED_TIME, 60L);
}

/**
 * The access token goes to the JSON API and nowhere else.  The tile
 * host takes signed URLs, and a URL from a response is not trusted
 * to name a host that should see the token.
 */
[[nodiscard]] constexpr bool
IsApiUrl(std::string_view url) noexcept
{
  return url.size() > SkySight::API_URL.size() &&
    url.starts_with(SkySight::API_URL) &&
    url[SkySight::API_URL.size()] == '/';
}

[[nodiscard]] std::string
ApiUrl(std::string_view path)
{
  std::string url{SkySight::API_URL};
  url += path;
  return url;
}

} // namespace

class HttpStatusError final : public std::runtime_error {
public:
  const unsigned status;
  const time_t retry_at;

  /** The "code" of the problem document, if there was one. */
  const std::string code;

  explicit HttpStatusError(unsigned _status, time_t _retry_at=0,
                           std::string _code={})
    :std::runtime_error("SkySight HTTP request failed"),
     status(_status), retry_at(_retry_at), code(std::move(_code)) {}
};

[[nodiscard]] static time_t
ParseRetryAfter(const Curl::Headers &headers, time_t now) noexcept
{
  const auto [begin, end] = headers.equal_range("retry-after");
  for (auto i = begin; i != end; ++i) {
    const auto value = std::string_view{i->second};
    if (const auto retry_at = SkySight::ParseRetryAfterSeconds(value, now);
        retry_at != 0)
      return retry_at;

    const auto date = curl_getdate(i->second.c_str(), nullptr);
    if (date > now)
      return date;
  }

  return 0;
}

/**
 * @param bearer the access token to send, or empty
 * @param post POST @p form instead of GET
 */
static Co::Task<SkySightRequest::Response>
RequestTask(CurlGlobal &curl, std::string url, std::string bearer,
            bool post, std::string form)
{
  CurlEasy easy{url.c_str()};
  Curl::Setup(easy);
  ConfigureSkySightTransfer(easy, 60);
  easy.SetFailOnError(false);

  CurlSlist headers;
  headers.Append("Accept: application/json");
  if (!bearer.empty())
    headers.Append(("Authorization: Bearer " + bearer).c_str());

  if (post) {
    easy.SetPost();
    /* an empty body still needs "Content-Length: 0" */
    easy.SetRequestBody(form);
    if (!form.empty())
      headers.Append("Content-Type: application/x-www-form-urlencoded");
  }

  easy.SetRequestHeaders(headers.Get());

  StringOutputStream body_stream;
  LimitedOutputStream limited_body{body_stream,
                                   SkySight::MAX_JSON_RESPONSE_BYTES};
  const auto response = co_await Curl::CoStreamRequest(curl, std::move(easy),
                                                       limited_body);
  co_return SkySightRequest::Response{
    response.status,
    ParseRetryAfter(response.headers, std::time(nullptr)),
    std::move(body_stream).GetValue(),
  };
}

static Co::Task<boost::json::value>
JsonTask(CurlGlobal &curl, std::string url, std::string bearer, bool post)
{
  const auto response = co_await RequestTask(curl, std::move(url),
                                             std::move(bearer), post, {});
  if (response.status != 200 && response.status != 201)
    throw HttpStatusError(response.status, response.retry_at,
                          SkySight::ParseProblemCode(response.body));

  boost::system::error_code ec;
  auto value = boost::json::parse(response.body, ec);
  if (ec)
    throw FmtRuntimeError("SkySight returned invalid JSON: {}",
                          ec.message());

  co_return value;
}

/**
 * @return the HTTP status: 200, or 204 if there is no data for this
 * tile, in which case the file is left empty
 */
static Co::Task<unsigned>
DownloadTileTask(CurlGlobal &curl, std::string url, AllocatedPath path)
{
  FileOutputStream file(path);
  TileHeaderStream header{file};
  LimitedOutputStream limited_file{header,
                                   SkySight::MAX_TILE_DOWNLOAD_BYTES};

  /* no "Accept" header: the tile host answers a wildcard with WebP,
     and with HTTP 406 if WebP is not accepted */
  CurlEasy easy{url.c_str()};
  Curl::Setup(easy);
  ConfigureSkySightTransfer(easy, 60);
  easy.SetFailOnError(false);

  const auto response = co_await Curl::CoStreamRequest(
    curl, std::move(easy), limited_file);
  if (response.status == 204) {
    if (file.Tell() != 0)
      throw std::runtime_error("SkySight sent a body with HTTP 204");
  } else if (response.status != 200)
    throw HttpStatusError(response.status,
                          ParseRetryAfter(response.headers,
                                          std::time(nullptr)));
  else if (file.Tell() == 0)
    /* an empty file means "no data here"; do not let a broken
       response pass for that */
    throw std::runtime_error("SkySight sent an empty tile");
  else if (!SkySight::IsTileImage(header.GetHeader(), file.Tell()))
    /* an error page that came with HTTP 200, for example: in the
       cache it would stand for the tile and never be replaced */
    throw std::runtime_error("SkySight sent a tile that is no image");

  file.Commit();
  co_return response.status;
}

Co::Task<bool>
SkySightRequest::RevokeAccount(CurlGlobal &curl,
                               SkySight::AccountToken account)
{
  /* revoking the refresh token ends the whole connection, the access
     tokens issued from it included */
  const bool refresh = !account.refresh_token.empty();
  const auto response = co_await RequestTask(
    curl, std::string{SkySight::REVOKE_URL}, {}, true,
    Net::Client::Auth::RevokeForm(SkySight::OAUTH_CLIENT_ID,
                                  refresh
                                  ? account.refresh_token
                                  : account.access_token,
                                  refresh
                                  ? "refresh_token"
                                  : "access_token"));
  if (response.status != 200) {
    const auto text = Net::Client::Auth::ErrorText(response.body);
    if (!text.empty())
      throw std::runtime_error(text);

    throw FmtRuntimeError("SkySight answered with HTTP status {}",
                          response.status);
  }

  co_return true;
}

SkySightRequest::SkySightRequest(SkySightAPI &_api, CurlGlobal &_curl,
                                 Path _cache_path) noexcept
  :api(_api),
   curl(_curl),
   cache_path(_cache_path),
   refresh_job(curl.GetEventLoop()),
   revoke_job(curl.GetEventLoop()),
   layers_job(curl.GetEventLoop()),
   availability_job(curl.GetEventLoop()),
   grant_job(curl.GetEventLoop()),
   observations_job(curl.GetEventLoop()),
   account_job(curl.GetEventLoop())
{
  LoadThrottleState();
}

SkySightRequest::~SkySightRequest() noexcept
{
  BeginShutdown();
}

void
SkySightRequest::BeginShutdown() noexcept
{
  if (shutting_down)
    return;

  shutting_down = true;
  CancelAll();
  refresh_job.Cancel();
  revoke_job.Cancel();
  refresh_running = false;
}

void
SkySightRequest::CancelAll() noexcept
{
  layers_job.Cancel();
  availability_job.Cancel();
  grant_job.Cancel();
  observations_job.Cancel();
  account_job.Cancel();
  layers_running = false;
  availability_running = false;
  grant_running = false;
  observations_running = false;
  account_running = false;
  availability_retry_at = 0;

  for (auto &i : tile_jobs)
    i.second->function.Cancel();

  tile_jobs.clear();
  pending_tiles.clear();
  pending_keys.clear();
  download_failures.Clear();
  tile_keys.clear();
  neighbour_keys.clear();
  tile_http_error_count.clear();
  preload_failures = 0;
  preload_resume_at = 0;
  neighbour_pacer.Reset();
}

void
SkySightRequest::UnwantTiles(
  TilePurpose purpose,
  const std::set<std::string, std::less<>> *keep) noexcept
{
  std::erase_if(pending_tiles, [this, purpose, keep](auto &tile) {
    if ((keep != nullptr && keep->contains(tile.key)) ||
        tile.Unwant(purpose))
      return false;

    pending_keys.erase(tile.key);
    return true;
  });

  for (auto i = tile_jobs.begin(); i != tile_jobs.end();) {
    auto &job = *i->second;
    if (job.finished ||
        (keep != nullptr && keep->contains(i->first)) ||
        job.Unwant(purpose)) {
      ++i;
      continue;
    }

    job.function.Cancel();
    i = tile_jobs.erase(i);
  }
}

void
SkySightRequest::CancelTileDownloads() noexcept
{
  UnwantTiles(TilePurpose::VIEW, nullptr);
  tile_http_error_count.clear();
  for (const auto &key : tile_keys)
    download_failures.Erase(key);
  tile_keys.clear();
}

void
SkySightRequest::CancelPreload() noexcept
{
  UnwantTiles(TilePurpose::PRELOAD, nullptr);
  preload_failures = 0;
  preload_resume_at = 0;
}

void
SkySightRequest::ReconcileTileDownloads(
  const std::set<std::string, std::less<>> &desired_keys) noexcept
{
  UnwantTiles(TilePurpose::VIEW, &desired_keys);

  for (auto i = tile_keys.begin(); i != tile_keys.end();) {
    if (desired_keys.contains(*i)) {
      ++i;
      continue;
    }

    download_failures.Erase(*i);
    i = tile_keys.erase(i);
  }
}

void
SkySightRequest::ReconcileNeighbourTiles(
  const std::set<std::string, std::less<>> &desired_keys) noexcept
{
  UnwantTiles(TilePurpose::NEIGHBOUR, &desired_keys);

  for (auto i = neighbour_keys.begin(); i != neighbour_keys.end();) {
    if (desired_keys.contains(*i)) {
      ++i;
      continue;
    }

    /* the map may have taken this tile over in the meantime; its
       failures are then forgotten when the map lets go of it */
    if (!tile_keys.contains(*i))
      download_failures.Erase(*i);

    i = neighbour_keys.erase(i);
  }
}

bool
SkySightRequest::HasPendingTileDownloads() const noexcept
{
  return !pending_tiles.empty() ||
    std::any_of(tile_jobs.begin(), tile_jobs.end(),
                [](const auto &entry) {
                  return !entry.second->finished;
                });
}

std::map<std::string, SkySightRequest::PendingDownloads, std::less<>>
SkySightRequest::CountPendingDownloads() const
{
  std::map<std::string, PendingDownloads, std::less<>> result;
  const auto count = [&result](const QueuedTile &tile) {
    auto &layer = result[tile.layer_id];
    if (tile.view)
      ++layer.view;
    if (tile.preload)
      layer.preload_steps.insert(tile.time);
  };

  for (const auto &tile : pending_tiles)
    count(tile);

  for (const auto &i : tile_jobs)
    if (!i.second->finished)
      count(*i.second);

  return result;
}

void
SkySightRequest::Configure() noexcept
{
  if (shutting_down)
    return;

  CancelAll();

  account = SkySight::LoadAccountToken();
  account_status = {};
  grant = {};
  authentication_failures.Reset();
  scope_rejected = false;
  unauthorized_count = 0;
  account_status_wanted = false;
  forbidden_until = 0;
  last_refresh_request = 0;
  last_grant_request = 0;
}

bool
SkySightRequest::IsConnected() const noexcept
{
  return account.IsConnectedAt(UnixNow());
}

bool
SkySightRequest::EnsureAccessToken()
{
  if (refresh_running)
    /* the old token may die with the refresh */
    return false;

  const uint32_t now = UnixNow();
  const bool usable = !account.access_token.empty() &&
    (account.access_expires_at == 0 || now < account.access_expires_at);
  const bool due = !account.refresh_token.empty() &&
    (!usable ||
     (account.access_expires_at != 0 &&
      now >= account.access_expires_at - std::min(
        account.access_expires_at, SkySight::ACCESS_REFRESH_MARGIN)));

  if (due && StartRefresh())
    return false;

  return usable;
}

bool
SkySightRequest::StartRefresh()
{
  if (shutting_down || refresh_running)
    return false;

  const auto now = std::time(nullptr);
  if (now < throttle_until || !authentication_failures.CanAttempt(now) ||
      !interactive_request_pacer.CanStart(now))
    return false;

  /* every refresh spends a refresh token; whatever goes wrong must
     not turn into a series of them */
  if (last_refresh_request != 0 &&
      now < last_refresh_request + REFRESH_MIN_INTERVAL)
    return false;

  last_refresh_request = now;
  interactive_request_pacer.OnStarted(now);
  refresh_token_at_start = account.refresh_token;
  refresh_running = true;

  try {
    refresh_job.Start(
      RequestTask(curl, std::string{SkySight::TOKEN_URL}, {}, true,
                  Net::Client::Auth::RefreshForm(SkySight::OAUTH_CLIENT_ID,
                                                 account.refresh_token)),
      [this](Response response) {
        OnRefreshResponse(std::move(response));
      },
      [this](std::exception_ptr error) {
        OnRefreshError(std::move(error));
      });
  } catch (...) {
    refresh_running = false;
    throw;
  }

  return true;
}

void
SkySightRequest::OnRefreshResponse(Response response) noexcept
{
  refresh_running = false;

  using Net::Client::Auth::DeviceFlowAction;
  Net::Client::Auth::DeviceFlow flow;
  flow.token.access_token = account.access_token;
  flow.token.refresh_token = refresh_token_at_start;
  flow.access_expires_at = account.access_expires_at;
  const auto action = flow.OnRefresh(response.status, response.body,
                                     UnixNow());

  const auto stored = SkySight::LoadAccountToken();
  if (stored.refresh_token != refresh_token_at_start) {
    /* the pilot has disconnected or connected again while this
       request was under way: the answer belongs to a connection that
       is gone */
    if (action == DeviceFlowAction::READY) {
      /* SkySight has renewed the tokens of that connection all the
         same.  Nobody else knows the new ones, so they are revoked
         here, or the connection would stay open at SkySight. */
      SkySight::AccountToken orphan;
      orphan.access_token = std::move(flow.token.access_token);
      orphan.refresh_token = std::move(flow.token.refresh_token);
      revoke_job.Start(
        RevokeAccount(curl, std::move(orphan)),
        [](bool) {},
        [](std::exception_ptr error) {
          LogError(error, "SkySight: ending the old connection failed");
        });
    }

    account = stored;
    TryPumpQueue();
    return;
  }

  const auto now = std::time(nullptr);
  switch (action) {
  case DeviceFlowAction::READY:
    account.access_token = std::move(flow.token.access_token);
    account.refresh_token = std::move(flow.token.refresh_token);
    account.access_expires_at = flow.access_expires_at;
    /* on disk before it is used: the old refresh token is spent, and
       this is the only copy of the new one */
    SkySight::SaveAccountToken(account);
    authentication_failures.Reset();
    LogFmt("SkySight: access token renewed");
    api.OnAuthenticated();
    break;

  case DeviceFlowAction::AUTHORIZE:
    /* "invalid_grant": the connection was revoked or has expired */
    account = {};
    SkySight::ClearAccountToken();
    authentication_failures.OnHttpFailure(response.status, now);
    LogFmt("SkySight: the server has ended this connection; "
           "connect again in the settings");
    CancelAll();
    api.OnAccountRejected();
    break;

  default:
    if (response.status == 429) {
      authentication_failures.OnHttpFailure(429, now, response.retry_at);
      Throttle(response.retry_at);
    } else
      authentication_failures.OnTransportFailure(now);

    LogFmt("SkySight: renewing the access token failed with HTTP {}",
           response.status);
    break;
  }

  TryPumpQueue();
}

void
SkySightRequest::OnRefreshError(std::exception_ptr error) noexcept
{
  refresh_running = false;

  const bool host_resolution_failure = IsHostResolutionFailure(error);
  if (host_resolution_failure)
    /* offline; do not let the backoff grow while there is no
       network */
    authentication_failures.Reset();
  else
    LogError(error, "SkySight: renewing the access token failed");

  authentication_failures.OnTransportFailure(std::time(nullptr));
  TryPumpQueue();
}

void
SkySightRequest::InvalidateAccessToken(std::string_view token) noexcept
{
  if (token.empty() || token != account.access_token)
    /* a newer token has replaced the refused one already */
    return;

  account.access_token.clear();
  account.access_expires_at = 0;
  SkySight::SaveAccountToken(account);

  if (++unauthorized_count >= MAX_UNAUTHORIZED ||
      account.refresh_token.empty()) {
    authentication_failures.OnHttpFailure(401, std::time(nullptr));
    LogFmt("SkySight: the server refuses this connection; "
           "connect again in the settings");
    api.OnAccountRejected();
  }
}

bool
SkySightRequest::EnsureGrant()
{
  const auto now = std::chrono::steady_clock::now();
  if (grant.ShouldRenew(now) && !grant_running) {
    const auto wall_now = std::time(nullptr);
    if (last_grant_request == 0 ||
        wall_now >= last_grant_request + GRANT_MIN_INTERVAL) {
      if (StartApiRequest(
            grant_running, grant_job, ApiUrl("/tiles/session"), true,
            "SkySight tile grant request failed",
            [this](boost::json::value value) {
              OnGrant(std::move(value));
            },
            [this](std::exception_ptr) {
              /* without a grant, nothing is downloaded, and nothing
                 fails either */
              neighbour_pacer.OnTrouble(std::time(nullptr));

              const auto preload = [](const QueuedTile &tile) {
                return tile.preload;
              };
              if (std::any_of(pending_tiles.begin(), pending_tiles.end(),
                              preload))
                OnPreloadTrouble();
            }))
        last_grant_request = wall_now;
    }
  }

  return grant.IsUsable(now);
}

void
SkySightRequest::OnGrant(boost::json::value value) noexcept
{
  try {
    grant = SkySight::ParseTileGrant(value,
                                     std::chrono::steady_clock::now());
    ++grant_serial;
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight tile grant parsing failed");
    return;
  }

  api.OnTileGrant();
  TryPumpQueue();
}

void
SkySightRequest::CleanupFinishedJobs()
{
  for (auto i = tile_jobs.begin(); i != tile_jobs.end();) {
    if (i->second->finished)
      i = tile_jobs.erase(i);
    else
      ++i;
  }
}

SkySightRequest::QueuedTile *
SkySightRequest::FindQueued(std::string_view key) noexcept
{
  if (!pending_keys.contains(key))
    return nullptr;

  const auto i = std::find_if(pending_tiles.begin(), pending_tiles.end(),
                              [key](const auto &tile) {
                                return tile.key == key;
                              });
  return i != pending_tiles.end() ? &*i : nullptr;
}

bool
SkySightRequest::RequeueTileJob(TileJob &job, time_t ready_at) noexcept
{
  try {
    pending_keys.insert(job.key);
    QueuedTile pending{std::move(static_cast<QueuedTile &>(job))};
    pending.ready_at = ready_at;
    pending_tiles.push_front(std::move(pending));
    return true;
  } catch (...) {
    LogError(std::current_exception(), "SkySight retry scheduling failed");
    return false;
  }
}

void
SkySightRequest::FinishPreloadTile(QueuedTile &tile, bool success) noexcept
{
  tile.preload = false;
  api.OnPreloadTileFinished(success);
}

void
SkySightRequest::OnPreloadTrouble() noexcept
{
  ++preload_failures;
  if (preload_failures >= MAX_PRELOAD_FAILURES) {
    LogFmt("SkySight: giving up on the preload after {} failed requests",
           preload_failures);
    CancelPreload();
    api.OnPreloadAborted();
    return;
  }

  /* 10, 20, 40 and 80 seconds: time for a network to come back */
  preload_resume_at = std::time(nullptr) +
    (time_t(10) << (preload_failures - 1));
}

bool
SkySightRequest::Poll() noexcept
{
  if (shutting_down)
    return false;

  PollAccountStatus();
  TryPumpQueue();

  if (throttle_until == 0 && throttle_resume_notification_pending) {
    throttle_resume_notification_pending = false;
    return true;
  }

  return false;
}

void
SkySightRequest::PumpQueue()
{
  if (shutting_down)
    return;

  CleanupFinishedJobs();

  const auto now = std::time(nullptr);
  if (now < throttle_until)
    return;

  if (throttle_until != 0)
    SetThrottleUntil(0);

  if (pending_tiles.empty())
    return;

  /* tiles nobody is waiting for pause after a failure, and the grant
     is not renewed for them alone */
  const bool neighbours_allowed = neighbour_pacer.CanStart(now);
  if (!neighbours_allowed &&
      std::none_of(pending_tiles.begin(), pending_tiles.end(),
                   [](const auto &tile) {
                     return tile.view || tile.preload;
                   }))
    return;

  if (!EnsureGrant())
    return;

  unsigned active_preloads = std::count_if(
    tile_jobs.begin(), tile_jobs.end(), [](const auto &entry) {
      return !entry.second->view;
    });

  while (tile_jobs.size() < MAX_ACTIVE_DOWNLOADS) {
    /* what the map is waiting for goes first */
    auto next = std::find_if(pending_tiles.begin(), pending_tiles.end(),
                             [now](const auto &tile) {
                               return tile.view && now >= tile.ready_at;
                             });
    if (next == pending_tiles.end()) {
      if (active_preloads >= MAX_ACTIVE_PRELOADS)
        break;

      /* then what the pilot may look at next */
      if (neighbours_allowed)
        next = std::find_if(pending_tiles.begin(), pending_tiles.end(),
                            [now](const auto &tile) {
                              return tile.neighbour &&
                                now >= tile.ready_at;
                            });
    }

    if (next == pending_tiles.end()) {
      /* all that is left is a preload */
      if (now < preload_resume_at)
        break;

      next = std::find_if(pending_tiles.begin(), pending_tiles.end(),
                          [now](const auto &tile) {
                            return tile.preload && now >= tile.ready_at;
                          });
      if (next == pending_tiles.end())
        break;
    }

    auto tile = std::move(*next);
    pending_tiles.erase(next);
    pending_keys.erase(tile.key);

    auto url = SkySight::MakeTileUrl(grant, tile.kind, tile.layer_id,
                                     tile.time, tile.tile);
    if (url.empty()) {
      /* this grant does not cover this kind of tile */
      download_failures.OnHttpFailure(tile.key, 404, now);
      LogTileHttpError(tile.layer_id, 0);
      if (tile.preload)
        FinishPreloadTile(tile, false);
      continue;
    }

    if (!tile.view)
      ++active_preloads;

    auto job = std::make_unique<TileJob>(curl.GetEventLoop(),
                                         std::move(tile), grant_serial);
    auto *job_ptr = job.get();
    const auto key = job_ptr->key;
    tile_jobs.emplace(key, std::move(job));

    try {
      job_ptr->function.Start(
        DownloadTileTask(curl, std::move(url),
                         AllocatedPath(job_ptr->path.c_str())),
        [this, key](unsigned status) {
          OnTileSuccess(key, status);
        },
        [this, key](std::exception_ptr error) {
          OnTileError(key, std::move(error));
        });
    } catch (...) {
      const bool preload = job_ptr->preload;
      tile_jobs.erase(key);
      if (preload)
        api.OnPreloadTileFinished(false);
      throw;
    }
  }
}

void
SkySightRequest::TryPumpQueue() noexcept
{
  try {
    PumpQueue();
  } catch (...) {
    LogError(std::current_exception(), "SkySight download scheduling failed");
  }
}

SkySightRequest::TileResult
SkySightRequest::DownloadTile(TileRequest &&request, TilePurpose purpose)
{
  if (shutting_down || !IsConnected() || NeedsReconnect())
    return TileResult::REFUSED;

  CleanupFinishedJobs();

  const bool view = purpose == TilePurpose::VIEW;
  QueuedTile tile{std::move(request)};

  /* also if the tile is already on its way for another purpose, or
     its failures would outlive the interest in it */
  if (view)
    tile_keys.insert(tile.key);
  else if (purpose == TilePurpose::NEIGHBOUR)
    neighbour_keys.insert(tile.key);

  bool added;
  if (const auto i = tile_jobs.find(tile.key); i != tile_jobs.end())
    added = i->second->Want(purpose);
  else if (auto *queued = FindQueued(tile.key); queued != nullptr)
    added = queued->Want(purpose);
  else {
    const auto now = std::time(nullptr);
    if (!download_failures.CanQueue(tile.key, now))
      return TileResult::REFUSED;

    /* the map asks again when the pause is over; a preload waits in
       the queue */
    if (view && now < throttle_until)
      return TileResult::REFUSED;

    tile.Want(purpose);
    pending_keys.insert(tile.key);
    pending_tiles.push_back(std::move(tile));
    added = true;
  }

  if (view)
    /* a preload is in no hurry: Poll() will start it */
    PumpQueue();

  return added ? TileResult::QUEUED : TileResult::WANTED;
}

bool
SkySightRequest::StartApiRequest(
  bool &running,
  UI::CoInjectFunction<boost::json::value> &job,
  std::string url, bool post, const char *context,
  std::function<void(boost::json::value)> on_success,
  std::function<void(std::exception_ptr)> on_error)
{
  if (shutting_down || running || NeedsReconnect())
    return false;

  const auto now = std::time(nullptr);
  if (now < throttle_until)
    return false;

  /* the account status is what explains a refusal, and it is served
     to accounts without a subscription */
  if (now < forbidden_until && &job != &account_job)
    return false;

  const bool authorized = IsApiUrl(url);
  if (authorized && !EnsureAccessToken())
    return false;

  if (!interactive_request_pacer.CanStart(now))
    return false;

  std::string token;
  if (authorized)
    token = account.access_token;

  running = true;
  interactive_request_pacer.OnStarted(now);

  try {
    job.Start(
      JsonTask(curl, std::move(url), token, post),
      [this, &running,
       on_success = std::move(on_success)](boost::json::value value) {
        running = false;
        unauthorized_count = 0;
        on_success(std::move(value));
      },
      [this, &running, &job, token, context,
       on_error = std::move(on_error)](std::exception_ptr error) {
        running = false;
        HandleApiError(error, token, context, &job == &account_job);
        if (on_error)
          on_error(std::move(error));
      });
  } catch (...) {
    running = false;
    throw;
  }

  return true;
}

void
SkySightRequest::HandleApiError(std::exception_ptr error,
                                std::string_view token,
                                const char *context,
                                bool account_request) noexcept
{
  try {
    std::rethrow_exception(error);
  } catch (const SkySight::ResourceLimitError &) {
    LogError(error, context);
  } catch (const HttpStatusError &http_error) {
    const auto now = std::time(nullptr);

    switch (http_error.status) {
    case 401:
      InvalidateAccessToken(token);
      break;

    case 403:
      if (token.empty()) {
        /* a signed URL was refused: the grant has expired */
        grant = {};
      } else if (http_error.code == "insufficient_scope") {
        /* this connection was approved with fewer permissions than
           the client needs now */
        scope_rejected = true;
        LogFmt("SkySight: this connection lacks a permission; "
               "connect again in the settings");
        api.OnAccountRejected();
        return;
      } else {
        /* the API has no error code that tells an inactive
           subscription apart: ask */
        forbidden_until = now + FORBIDDEN_RETRY_SECONDS;
        account_status_wanted = !account_request;
      }
      break;

    case 429:
      Throttle(http_error.retry_at);
      return;
    }

    LogFmt("{} with HTTP {}", context, http_error.status);
  } catch (...) {
    if (!IsHostResolutionFailure(error))
      LogError(error, context);
  }
}

bool
SkySightRequest::RequestLayers()
{
  return StartApiRequest(
    layers_running, layers_job, ApiUrl("/layers?model=global"), false,
    "SkySight layers request failed",
    [this](boost::json::value value) {
      api.OnLayers(std::move(value));
    });
}

bool
SkySightRequest::RequestAvailability(GeoPoint location, time_t day)
{
  if (!location.IsValid() || day <= 0)
    return false;

  if (std::time(nullptr) < availability_retry_at)
    return false;

  const auto date = BrokenDateTime::FromUnixTime(day);
  const auto query = FmtBuffer<96>(
    "/forecasts/latest?lat={:.2f}&lon={:.2f}&date={:04}-{:02}-{:02}",
    location.latitude.Degrees(), location.longitude.Degrees(),
    date.year, date.month, date.day);

  if (!StartApiRequest(
        availability_running, availability_job, ApiUrl(query.c_str()),
        false,
        "SkySight forecast availability request failed",
        [this](boost::json::value value) {
          availability_retry_at = 0;
          api.OnAvailability(availability_day, std::move(value));
        },
        [this](std::exception_ptr) {
          availability_retry_at = std::time(nullptr) +
            AVAILABILITY_RETRY_SECONDS;
          api.OnAvailabilityError(availability_day);
        }))
    return false;

  availability_day = day;
  return true;
}

bool
SkySightRequest::RequestObservationStatus()
{
  if (observations_running || !IsConnected() || !EnsureGrant() ||
      grant.satellite_status_url.empty())
    return false;

  /* a signed URL on the tile host: no access token (see IsApiUrl()) */
  return StartApiRequest(
    observations_running, observations_job, grant.satellite_status_url,
    false, "SkySight observation status request failed",
    [this](boost::json::value value) {
      api.OnObservationStatus(std::move(value));
    });
}

void
SkySightRequest::RequestAccountStatus() noexcept
{
  account_status_wanted = true;
  PollAccountStatus();
}

void
SkySightRequest::PollAccountStatus() noexcept
{
  const bool no_access =
    account_status.state != SkySight::AccountStatus::State::UNKNOWN &&
    !account_status.has_access;

  const auto now = std::time(nullptr);
  if (no_access && now >= forbidden_until) {
    /* nothing but this question goes to the server until the pilot
       has a subscription again */
    forbidden_until = now + FORBIDDEN_RETRY_SECONDS;
    account_status_wanted = true;
  }

  if (!account_status_wanted)
    return;

  try {
    if (!StartApiRequest(
          account_running, account_job, ApiUrl("/account/status"), false,
          "SkySight account status request failed",
          [this, no_access](boost::json::value value) {
            try {
              account_status = SkySight::ParseAccountStatus(value);
            } catch (...) {
              LogError(std::current_exception(),
                       "SkySight account status parsing failed");
              return;
            }

            if (no_access && account_status.has_access)
              /* the subscription is back */
              forbidden_until = 0;

            api.OnAccountStatus();
          }))
      /* not now; Poll() tries again */
      return;
  } catch (...) {
    LogError(std::current_exception(),
             "SkySight account status request failed");
  }

  account_status_wanted = false;
}

void
SkySightRequest::OnTileSuccess(const std::string &key,
                               [[maybe_unused]] unsigned status) noexcept
{
  if (auto i = tile_jobs.find(key); i != tile_jobs.end()) {
    auto &job = *i->second;
    job.finished = true;
    download_failures.OnSuccess(key);
    tile_keys.erase(key);
    neighbour_keys.erase(key);

    /* whatever was wrong with the network is over */
    preload_failures = 0;
    preload_resume_at = 0;
    neighbour_pacer.Reset();

    if (job.preload)
      FinishPreloadTile(job, true);

    if (job.view)
      api.OnTileDownloadStateChanged();
  }

  TryPumpQueue();
}

void
SkySightRequest::OnTileError(const std::string &key,
                             std::exception_ptr error) noexcept
{
  TileJob *failed_job = nullptr;
  if (auto i = tile_jobs.find(key); i != tile_jobs.end()) {
    i->second->finished = true;
    failed_job = i->second.get();
  }

  const std::string layer_id = failed_job != nullptr
    ? failed_job->layer_id
    : std::string{};

  /* try this tile again? */
  bool retry = false;
  time_t ready_at = 0;

  /* was it the network or the server, and not this tile? */
  bool trouble = false;

  const auto now = std::time(nullptr);

  try {
    std::rethrow_exception(error);
  } catch (const SkySight::ResourceLimitError &) {
    download_failures.OnHttpFailure(key, 400, now);
    LogError(error, "SkySight tile download exceeded its size limit");
  } catch (const HttpStatusError &http_error) {
    const auto retry_at = http_error.status == 429
      ? throttle_fallback.OnThrottle(now, http_error.retry_at)
      : http_error.retry_at;
    const auto decision = download_failures.OnHttpFailure(
      key, http_error.status, now, retry_at);
    if (http_error.status == 429) {
      Throttle(http_error.retry_at);
    } else if (decision.action ==
               SkySight::RequestFailureAction::Reauthenticate) {
      /* the grant that signed this URL is no good (any more); a
         newer one is not to blame */
      if (failed_job != nullptr &&
          failed_job->grant_serial == grant_serial)
        grant = {};
    } else if (decision.action == SkySight::RequestFailureAction::Retry)
      trouble = true;

    retry = decision.action != SkySight::RequestFailureAction::Terminal;
    ready_at = decision.ready_at;
    if (!retry)
      LogTileHttpError(layer_id, http_error.status);
  } catch (...) {
    const bool host_resolution_failure = IsHostResolutionFailure(error);
    if (host_resolution_failure)
      download_failures.Erase(key);
    const auto decision = download_failures.OnTransportFailure(key, now);
    retry = true;
    ready_at = decision.ready_at;
    trouble = true;
    if (!host_resolution_failure)
      LogError(error, "SkySight tile download failed");
  }

  /* does anything the pilot sees depend on this tile? */
  bool shown = true;

  if (failed_job != nullptr) {
    const bool preload = failed_job->preload;
    const bool view = failed_job->view;
    shown = view || preload;

    if (retry && RequeueTileJob(*failed_job, ready_at)) {
      /* the map keeps trying for as long as it shows this place; a
         preload must come to an end, and the tiles nobody is waiting
         for must not be tried again and again without a network */
      if (trouble && !view) {
        if (preload)
          OnPreloadTrouble();
        else
          neighbour_pacer.OnTrouble(now);
      }
    } else if (preload)
      FinishPreloadTile(*failed_job, false);
  }

  TryPumpQueue();
  if (shown)
    api.OnTileDownloadStateChanged();
}

AllocatedPath
SkySightRequest::GetThrottleCachePath() const noexcept
{
  return AllocatedPath::Build(cache_path,
                              SkySightCache::THROTTLE_CACHE_FILENAME);
}

void
SkySightRequest::LoadThrottleState() noexcept
{
  const auto path = GetThrottleCachePath();

  try {
    FileLineReaderA reader(path);
    const char *line = reader.ReadLine();
    if (line == nullptr || *line == 0) {
      ClearThrottleState();
      return;
    }

    const auto persisted_until = std::strtoll(line, nullptr, 10);
    const auto now = std::time(nullptr);
    if (persisted_until <= now) {
      ClearThrottleState();
      return;
    }

    throttle_until = persisted_until;
  } catch (...) {
    ClearThrottleState();
  }
}

void
SkySightRequest::StoreThrottleState() noexcept
{
  if (throttle_until <= std::time(nullptr)) {
    ClearThrottleState();
    return;
  }

  try {
    FileOutputStream file{GetThrottleCachePath()};
    const auto buffer = FmtBuffer<32>("{}\n", (long long)throttle_until);
    file.Write(std::as_bytes(std::span{buffer.c_str(), std::strlen(buffer.c_str())}));
    file.Commit();
  } catch (...) {
  }
}

void
SkySightRequest::ClearThrottleState() noexcept
{
  throttle_until = 0;
  File::Delete(GetThrottleCachePath());
}

void
SkySightRequest::SetThrottleUntil(time_t value) noexcept
{
  throttle_until = value;
  if (throttle_until > std::time(nullptr)) {
    throttle_resume_notification_pending = true;
    StoreThrottleState();
  } else
    ClearThrottleState();
}

void
SkySightRequest::Throttle(time_t retry_at) noexcept
{
  const auto now = std::time(nullptr);
  SetThrottleUntil(throttle_fallback.OnThrottle(now, retry_at));
  api.OnThrottle();
  LogThrottleNotice(retry_at > now);
}

void
SkySightRequest::LogThrottleNotice(bool server_retry_after) noexcept
{
  const auto now = std::time(nullptr);
  if (last_throttle_notice != 0 &&
      now < last_throttle_notice + SkySight::THROTTLE_FALLBACK_SECONDS)
    return;

  last_throttle_notice = now;
  LogFmt("SkySight throttled by server (HTTP 429), pausing requests for {} "
         "seconds ({})", unsigned(GetThrottleRemainingSeconds()),
         server_retry_after ? "server Retry-After" : "client fallback");
}

void
SkySightRequest::LogTileHttpError(std::string_view layer_id,
                                  unsigned status) noexcept
{
  const auto bucket = FmtBuffer<96>("{}|{}", layer_id, status);
  auto &count = tile_http_error_count[std::string{bucket.c_str()}];
  ++count;

  if (status == 0) {
    if (count == 1)
      LogFmt("SkySight: the tile grant has no URL for layer '{}'",
             layer_id);
  } else if (count == 1)
    LogFmt("SkySight tile download failed with HTTP {} for layer '{}'; "
           "suppressing repeats", status, layer_id);
  else if ((count % 20) == 0)
    LogFmt("SkySight tile download still failing with HTTP {} for layer "
           "'{}' ({} failures)", status, layer_id, count);
}
