// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Client.hpp"
#include "lib/curl/CoRequest.hxx"
#include "lib/curl/Easy.hxx"
#include "lib/curl/Setup.hxx"
#include "lib/curl/Slist.hxx"
#include "lib/fmt/RuntimeError.hxx"
#include "util/NumberParser.hxx"
#include "co/Task.hxx"
#include "co/InjectTask.hxx"
#include <condition_variable>
#include <mutex>
#include <fmt/format.h>
#include <stdexcept>
#include "lib/curl/Global.hxx"

namespace {

struct SyncCompletion {
  std::mutex mutex;
  std::condition_variable cv;
  std::exception_ptr error;
  bool done = false;

  void OnDone(std::exception_ptr e) noexcept {
    const std::lock_guard lock{mutex};
    error = std::move(e);
    done = true;
    cv.notify_one();
  }
};

}

namespace LiveTracking {

static void
RequireTlsVerification(CurlEasy &easy)
{
  easy.SetVerifyHost(true);
  easy.SetVerifyPeer(true);
}

Co::Task<std::string>
Client::Request(std::string request)
{
  /* a GET request is a path below the service's URL */
  const std::string url = service.post
    ? std::string{service.url}
    : std::string{service.url} + request;

  CurlEasy easy{url.c_str()};
  Curl::Setup(easy);
  easy.SetTimeout(30);

  if (service.keep_tracking_on_ground &&
      request.find("action=track_end") != std::string::npos)
    easy.SetTimeout(10);

  easy.SetFailOnError();

  /* libcurl does not copy the body and the headers; both stay in this
     coroutine's frame until the request has finished */
  CurlSlist headers;
  if (service.post) {
    easy.SetPost();
    easy.SetRequestBody(request);

    headers.Append("Content-Type: application/x-www-form-urlencoded");
    easy.SetRequestHeaders(headers.Get());
  }

  const auto response =
    co_await Curl::CoRequest(curl, std::move(easy), {},
                             service.verify_tls
                             ? RequireTlsVerification
                             : nullptr);

  const auto reply = ParseReply(response.body);

  if (!reply)
    throw MalformedReplyError(
      fmt::format("Unexpected reply from {}", service.name));

  if (reply->IsRateLimited())
    throw RateLimitError(fmt::format("{}: {} ({})", service.name,
                                     reply->message, reply->code));

  if (!reply->IsOK())
    throw ServerError(fmt::format("{}: {} ({})", service.name,
                                  reply->message, reply->code));

  co_return std::string{reply->data};
}

Co::Task<UserID>
Client::GetUserID(const char *username, const char *password)
{
  /* login uses session id 0 */
  const std::string data =
    co_await Request(service.login(app,
                                   MakeToken(password, 0,
                                             service.app_secret),
                                   username));

  const auto user_id = ParseInteger<UserID>(data);
  if (!user_id || *user_id == 0)
    throw FmtRuntimeError("{} sent no user id", service.name);

  co_return *user_id;
}

Co::Task<void>
Client::SendPosition(const Session &session, unsigned packet_id,
                     const Fix &fix, const TrackInfo *info)
{
  /* the request is built before the coroutine starts, so the
     references do not have to outlive this call */
  return [](Client &client, std::string request) -> Co::Task<void> {
    co_await client.Request(std::move(request));
  }(*this, service.track(app, session, packet_id, fix, info));
}

Co::Task<void>
Client::EndTracking(const Session &session, unsigned packet_id,
                    TrackEndStatus status)
{
  return [](Client &client, std::string request) -> Co::Task<void> {
    co_await client.Request(std::move(request));
  }(*this, service.track_end(app, session, packet_id, status));
}

void
Client::EndTrackingSync(const Session &session, unsigned packet_id,
                       TrackEndStatus status)
{
  SyncCompletion completion;
  Co::InjectTask inject{curl.GetEventLoop()};

  auto task = [](Client &client, Session session, unsigned packet_id,
                 TrackEndStatus status) -> Co::InvokeTask {
    co_await client.EndTracking(session, packet_id, status);
  }(*this, session, packet_id, status);

  inject.Start(std::move(task),
               BIND_METHOD(completion, &SyncCompletion::OnDone));

  std::unique_lock lock{completion.mutex};
  completion.cv.wait(lock, [&]() {
    return completion.done;
  });

  if (completion.error)
    std::rethrow_exception(std::move(completion.error));
}

} // namespace LiveTracking
