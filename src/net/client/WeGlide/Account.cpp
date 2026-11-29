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

#include <atomic>
#include <chrono>

namespace WeGlide {
namespace {

uint32_t
UnixNow() noexcept
{
  const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
    std::chrono::system_clock::now().time_since_epoch()).count();
  if (seconds <= 0)
    return 0;
  if (static_cast<uint64_t>(seconds) > 0xffffffffu)
    return 0xffffffffu;
  return static_cast<uint32_t>(seconds);
}

std::atomic<bool> sign_in_open{false};
std::atomic<bool> refresh_busy{false};

bool
AccessExpired(const AccountToken &account, uint32_t now) noexcept
{
  return !account.access_token.empty() &&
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

Co::Task<RefreshOutcome>
RefreshAccount(CurlGlobal &curl, AccountToken &account)
{
  if (IsSignInOpen())
    co_return RefreshOutcome::UNCHANGED;

  const uint32_t now = UnixNow();
  Net::Client::Auth::DeviceFlow flow;
  flow.token.access_token = account.access_token;
  flow.token.refresh_token = account.refresh_token;
  flow.access_expires_at = account.access_expires_at;

  using Net::Client::Auth::DeviceFlowAction;
  if (flow.Next(now, kAccessRefreshMargin) != DeviceFlowAction::REFRESH) {
    if (AccessExpired(account, now))
      account.access_token.clear();
    co_return account.access_token.empty()
      ? RefreshOutcome::FAILED
      : RefreshOutcome::UNCHANGED;
  }

  if (refresh_busy.exchange(true, std::memory_order_relaxed))
    co_return RefreshOutcome::UNCHANGED;

  struct ClearBusy {
    ~ClearBusy() noexcept {
      refresh_busy.store(false, std::memory_order_relaxed);
    }
  } clear_busy;

  const auto form = Net::Client::Auth::RefreshForm(kOAuthClientId,
                                                   account.refresh_token);
  const std::string url{kTokenUrl};
  CurlEasy easy{url.c_str()};
  Curl::Setup(easy);
  easy.SetTimeout(30);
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
  co_return action == DeviceFlowAction::READY
    ? RefreshOutcome::UPDATED
    : RefreshOutcome::FAILED;
}

Co::Task<bool>
EnsureUserId(CurlGlobal &curl, AccountToken &account)
{
  if (account.user_id != 0 || account.access_token.empty())
    co_return account.user_id != 0;

  const std::string url = std::string{WeGlideSettings::default_url} +
                          "/user/me";
  CurlEasy easy{url.c_str()};
  Curl::Setup(easy);
  easy.SetTimeout(30);

  const std::string authorization =
    std::string{"Authorization: Bearer "} + account.access_token;
  CurlSlist headers;
  headers.Append(authorization.c_str());
  easy.SetRequestHeaders(headers.Get());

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
