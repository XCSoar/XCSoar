// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Account.hpp"
#include "Auth.hpp"
#include "Settings.hpp"
#include "Profile/Profile.hpp"
#include "co/Task.hxx"
#include "lib/curl/CoRequest.hxx"
#include "lib/curl/Easy.hxx"
#include "lib/curl/Setup.hxx"
#include "lib/curl/Slist.hxx"
#include "time/SystemClock.hxx"

#include <atomic>

namespace WeGlide {
namespace {

std::atomic<bool> sign_in_open{false};
std::atomic<bool> refresh_busy{false};

bool
AccessExpired(const AccountToken &account, uint32_t now) noexcept
{
  return account.HasAccessToken() &&
         account.access_expires_at != 0 &&
         now >= account.access_expires_at;
}

} // namespace

void
SetSignInOpen(bool open) noexcept
{
  sign_in_open.store(open, std::memory_order_relaxed);
}

bool
IsSignInOpen() noexcept
{
  return sign_in_open.load(std::memory_order_relaxed);
}

AccountToken
LoadAccountToken() noexcept
{
  AccountToken account;
  Profile::Get(ProfileKeys::WeGlideAccessToken, account.access_token);
  Profile::Get(ProfileKeys::WeGlideRefreshToken, account.refresh_token);
  unsigned expiry = 0;
  if (Profile::Get(ProfileKeys::WeGlideAccessExpiry, expiry))
    account.access_expires_at = expiry;
  unsigned user_id = 0;
  if (Profile::Get(ProfileKeys::WeGlideUserId, user_id))
    account.user_id = user_id;
  return account;
}

void
SaveAccountToken(const AccountToken &account,
                 bool keep_stored_id) noexcept
{
  // A refresh that loaded before the id was known must not clear it.
  // Disconnect saves an empty refresh token and does clear it.
  // A new sign-in does not keep the previous account's id.
  uint32_t user_id = account.user_id;
  if (keep_stored_id && user_id == 0 && !account.refresh_token.empty()) {
    unsigned existing = 0;
    if (Profile::Get(ProfileKeys::WeGlideUserId, existing))
      user_id = existing;
  }

  Profile::Set(ProfileKeys::WeGlideAccessToken, account.access_token);
  Profile::Set(ProfileKeys::WeGlideRefreshToken, account.refresh_token);
  Profile::Set(ProfileKeys::WeGlideAccessExpiry, account.access_expires_at);
  Profile::Set(ProfileKeys::WeGlideUserId, user_id);
  Profile::Save();
}

bool
AccessTokenUsable(const AccountToken &account) noexcept
{
  return AccessTokenUsableAt(account, UnixNow());
}

bool
HasLogin(const AccountToken &account) noexcept
{
  return HasLoginAt(account, UnixNow());
}

void
ApplyAuthorization(CurlEasy &easy, CurlSlist &headers,
                   std::string_view authorization)
{
  if (authorization.empty())
    return;
  /* curl_slist_append copies the text. string_view is not terminated. */
  const std::string text{authorization};
  headers.Append(text.c_str());
  easy.SetRequestHeaders(headers.Get());
}

void
CommitRefresh(const AccountToken &account, RefreshResult &result,
              std::string_view refresh_at_start,
              bool learned_user_id) noexcept
{
  const bool posted = result.posted;
  result.posted = false;
  const auto profile = LoadAccountToken().refresh_token;
  if (ShouldSaveRefreshedAccount(result.outcome, profile,
                                 refresh_at_start, learned_user_id))
    SaveAccountToken(account);
  if (posted)
    refresh_busy.store(false, std::memory_order_relaxed);
}

Co::Task<RefreshResult>
RefreshAccount(CurlGlobal &curl, AccountToken &account)
{
  if (IsSignInOpen())
    co_return RefreshResult{};

  const uint32_t now = UnixNow();
  Net::Client::Auth::DeviceFlow flow;
  flow.token.access_token = account.access_token;
  flow.token.refresh_token = account.refresh_token;
  flow.access_expires_at = account.access_expires_at;

  using Net::Client::Auth::DeviceFlowAction;
  if (flow.Next(now, kAccessRefreshMargin) != DeviceFlowAction::REFRESH) {
    if (AccessExpired(account, now))
      account.access_token.clear();
    co_return RefreshResult{account.HasAccessToken()
                              ? RefreshOutcome::UNCHANGED
                              : RefreshOutcome::FAILED,
                            false};
  }

  if (refresh_busy.exchange(true, std::memory_order_relaxed))
    co_return RefreshResult{};

  /* Released here only when the POST throws. A finished POST stays
     held until CommitRefresh() has written the profile. Every caller
     must reach CommitRefresh() on its result, or the flag stays held
     and background refresh is disabled for good. */
  struct ClearBusy {
    bool release = true;
    ~ClearBusy() noexcept {
      if (release)
        refresh_busy.store(false, std::memory_order_relaxed);
    }
  } clear_busy;

  const auto form = Net::Client::Auth::RefreshForm(kOAuthClientId,
                                                   account.refresh_token);
  const std::string url = WeGlideSettings::Url("/auth/token");
  CurlEasy easy{url.c_str()};
  Curl::Setup(easy);
  easy.SetTimeout(Net::Client::Auth::kHttpTimeoutSeconds);
  easy.SetPost();
  easy.SetRequestBody(form);

  CurlSlist headers;
  headers.Append("Content-Type: application/x-www-form-urlencoded");
  easy.SetRequestHeaders(headers.Get());

  const auto response = co_await Curl::CoRequest(curl, std::move(easy));
  const auto action = flow.OnRefresh(response.status, response.body,
                                     UnixNow());
  account.access_token = std::move(flow.token.access_token);
  account.refresh_token = std::move(flow.token.refresh_token);
  account.access_expires_at = flow.access_expires_at;
  if (action != DeviceFlowAction::READY &&
      AccessExpired(account, UnixNow()))
    account.access_token.clear();
  clear_busy.release = false;
  co_return RefreshResult{action == DeviceFlowAction::READY
                            ? RefreshOutcome::UPDATED
                            : RefreshOutcome::FAILED,
                          true};
}

Co::Task<bool>
EnsureUserId(CurlGlobal &curl, AccountToken &account)
{
  if (account.user_id != 0 || !account.HasAccessToken())
    co_return account.user_id != 0;

  const std::string url = WeGlideSettings::Url("/user/me");
  CurlEasy easy{url.c_str()};
  Curl::Setup(easy);
  easy.SetTimeout(Net::Client::Auth::kHttpTimeoutSeconds);

  CurlSlist headers;
  ApplyAuthorization(easy, headers, BearerHeader(account.access_token));

  const auto response = co_await Curl::CoRequest(curl, std::move(easy));
  if (response.status != 200)
    co_return false;

  const auto id = ParseUserId(response.body);
  if (!id)
    co_return false;
  account.user_id = *id;
  co_return true;
}

} // namespace WeGlide
