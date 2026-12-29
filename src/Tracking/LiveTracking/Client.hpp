// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Protocol.hpp"

#include <stdexcept>
#include <string>

class CurlGlobal;
namespace Co { template<typename T> class Task; }

namespace LiveTracking {

/** The server rejected a request because of its rate limit. */
class RateLimitError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

/** The server rejected a request for a non-transient reason. */
class ServerError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

/** The server returned a response that could not be parsed. */
class MalformedReplyError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

/**
 * A client for the tracking API of one #Service.  Every method throws
 * with the server's message when a request fails.
 */
class Client final {
  CurlGlobal &curl;
  const Service &service;
  AppInfo app;

public:
  Client(CurlGlobal &_curl, const Service &_service,
         const AppInfo &_app) noexcept
    :curl(_curl), service(_service), app(_app) {}

  /**
   * @param device_id must stay valid until the next call, and must
   * not change while a request is running
   */
  void SetDeviceID(std::string_view device_id) noexcept {
    app.device_id = device_id;
  }

  /**
   * Logs in and returns the user id.
   *
   * @param username Case-insensitive username
   * @param password Case-insensitive password
   */
  Co::Task<UserID> GetUserID(const char *username, const char *password);

  /**
   * Sends one fix.  @p info goes with packet 1 only.
   */
  Co::Task<void> SendPosition(const Session &session, unsigned packet_id,
                              const Fix &fix, const TrackInfo *info);

  /** Ends the session after landing. */
  Co::Task<void> EndTracking(const Session &session, unsigned packet_id,
                             TrackEndStatus status);

  void EndTrackingSync(const Session &session, unsigned packet_id,
                      TrackEndStatus status);

private:
  /**
   * Sends a request built by the #Service (a path for a GET service,
   * a form body for a POST service) and returns the data lines of a
   * successful reply.
   */
  Co::Task<std::string> Request(std::string request);
};

} // namespace LiveTracking
