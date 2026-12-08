// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <boost/json.hpp>

#include <cmath>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

class CurlEasy;
class CurlGlobal;
class CurlSlist;

namespace Co { template<typename T> class Task; }

namespace WeGlide {

/** True when @p access_token can be sent as a bearer. */
[[nodiscard]] inline bool
HasAccessToken(std::string_view access_token) noexcept
{
  return !access_token.empty();
}

/** Bearer token stored in the profile. Not copied into settings. */
struct AccountToken {
  std::string access_token;
  std::string refresh_token;
  uint32_t access_expires_at = 0;
  /** From `GET /v1/user/me`. Not written into the Pilot setting. */
  uint32_t user_id = 0;

  [[nodiscard]] bool HasAccessToken() const noexcept {
    return WeGlide::HasAccessToken(access_token);
  }
};

/** `Authorization: Bearer …`, or empty when there is no token. */
[[nodiscard]] inline std::string
BearerHeader(std::string_view access_token)
{
  if (!HasAccessToken(access_token))
    return {};
  std::string header{"Authorization: Bearer "};
  header.append(access_token);
  return header;
}

enum class RefreshOutcome : uint8_t {
  /** Still valid, or the sign-in dialog already owns the token endpoint. */
  UNCHANGED,
  /** A new access token was stored in @p account. */
  UPDATED,
  /**
   * No usable access token. The refresh token is cleared only when
   * the server answers invalid_grant; a transient failure keeps it.
   * An expired access token is cleared either way.
   */
  FAILED,
};

/**
 * Result of one RefreshAccount() call.
 *
 * @c posted means this call reached the token endpoint and still
 * holds the single-refresh flag. CommitRefresh() writes the profile
 * and then lets the next refresh POST.
 */
struct RefreshResult {
  RefreshOutcome outcome = RefreshOutcome::UNCHANGED;
  bool posted = false;
};

/** The sign-in dialog is polling the token endpoint. */
void
SetSignInOpen(bool open) noexcept;

[[nodiscard]] bool
IsSignInOpen() noexcept;

[[nodiscard]] AccountToken
LoadAccountToken() noexcept;

/**
 * @param keep_stored_id When the saved account has no user id, keep
 * the id already in the profile. A new sign-in passes false so the
 * previous account's id is not reused.
 */
void
SaveAccountToken(const AccountToken &account,
                 bool keep_stored_id = true) noexcept;

/**
 * Save a refresh result only when this operation still owns the
 * refresh token. A newer sign-in or refresh must not be overwritten.
 * An unchanged result is not written back, unless this call learned
 * a user id while it still owned the refresh token.
 */
[[nodiscard]] constexpr bool
ShouldSaveRefreshedAccount(RefreshOutcome outcome,
                           std::string_view profile_refresh,
                           std::string_view refresh_at_start,
                           bool learned_user_id = false) noexcept
{
  return profile_refresh == refresh_at_start &&
         (outcome != RefreshOutcome::UNCHANGED || learned_user_id);
}

/** `id` from `GET /v1/user/me`. Zero and a missing id are rejected. */
[[nodiscard]] inline std::optional<uint32_t>
ParseUserId(std::string_view json) noexcept
{
  try {
    const auto body = boost::json::parse(json);
    if (!body.is_object())
      return std::nullopt;
    const auto *id = body.as_object().if_contains("id");
    if (id == nullptr)
      return std::nullopt;

    if (const auto u = id->if_uint64();
        u && *u > 0 && *u <= 0xffffffffu)
      return static_cast<uint32_t>(*u);
    if (const auto i = id->if_int64();
        i && *i >= 1 && static_cast<uint64_t>(*i) <= 0xffffffffu)
      return static_cast<uint32_t>(*i);
    if (const auto d = id->if_double();
        d && *d >= 1 && *d <= 4294967295.0 && std::floor(*d) == *d)
      return static_cast<uint32_t>(*d);
    return std::nullopt;
  } catch (...) {
    return std::nullopt;
  }
}

/**
 * The access token can still be sent. An unset expiry is treated as
 * usable. @p now is Unix seconds.
 */
/* Not constexpr: Kobo's libstdc++ string::empty() is not. */
[[nodiscard]] inline bool
AccessTokenUsableAt(const AccountToken &account, uint32_t now) noexcept
{
  return account.HasAccessToken() &&
         (account.access_expires_at == 0 || now < account.access_expires_at);
}

[[nodiscard]] bool
AccessTokenUsable(const AccountToken &account) noexcept;

/**
 * The pilot can sign a request: the access token is still usable,
 * or a refresh token can replace it.
 */
[[nodiscard]] inline bool
HasLoginAt(const AccountToken &account, uint32_t now) noexcept
{
  return AccessTokenUsableAt(account, now) ||
         !account.refresh_token.empty();
}

[[nodiscard]] bool
HasLogin(const AccountToken &account) noexcept;

/**
 * Attach @p authorization when it is not empty. Curl copies the
 * text, so the string may end with this call.
 */
void
ApplyAuthorization(CurlEasy &easy, CurlSlist &headers,
                   std::string_view authorization);

/**
 * One refresh POST when the access token is inside the margin.
 * A second caller while that POST is running, or while its result
 * has not been saved, returns UNCHANGED and does not POST.
 *
 * Runs on the network thread. The caller passes the result to
 * CommitRefresh() on the UI thread. Does nothing while the sign-in
 * dialog is open.
 */
[[nodiscard]] Co::Task<RefreshResult>
RefreshAccount(CurlGlobal &curl, AccountToken &account);

/**
 * Write a refresh result, then allow the next refresh POST.
 * A result that did not POST can still be saved. Releasing the
 * flag is unconditional when @p result.posted is set.
 */
void
CommitRefresh(const AccountToken &account, RefreshResult &result,
              std::string_view refresh_at_start,
              bool learned_user_id = false) noexcept;

/**
 * Set @c account.user_id from `GET /v1/user/me` when it is still 0
 * and an access token is present.
 */
[[nodiscard]] Co::Task<bool>
EnsureUserId(CurlGlobal &curl, AccountToken &account);

} // namespace WeGlide
