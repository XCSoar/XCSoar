// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "net/client/WeGlide/Account.hpp"
#include "net/client/WeGlide/Auth.hpp"
#include "net/client/auth/DeviceFlow.hpp"
#include "TestUtil.hpp"

using Net::Client::Auth::DeviceFlow;
using Net::Client::Auth::DeviceFlowAction;

static constexpr char kAuthorize[] =
  R"({"device_code":"dev","user_code":"KWVP-QLSW",)"
  R"("verification_uri":"https://api.weglide.org/v1/auth/device",)"
  R"("verification_uri_complete":"https://api.weglide.org/v1/auth/device?user_code=KWVP-QLSW",)"
  R"("expires_in":1800,"interval":5})";

static constexpr char kGranted[] =
  R"({"token_type":"Bearer","access_token":"access-1",)"
  R"("expires_in":864000,"refresh_token":"refresh-1",)"
  R"("scope":"upload declare copilot:layers"})";

static void
TestAuthorizeAndPoll()
{
  DeviceFlow flow;
  ok1(flow.Next(1'000, 60) == DeviceFlowAction::AUTHORIZE);
  ok1(!flow.OnAuthorize("{", 1'000));
  ok1(flow.OnAuthorize(kAuthorize, 1'000));
  ok1(flow.pending.user_code == "KWVP-QLSW");
  ok1(flow.pending.verification_uri_complete.find("KWVP-QLSW") !=
      std::string::npos);
  ok1(flow.device_expires_at == 1'000 + 1800);
  ok1(flow.poll_interval_seconds == 5);
  ok1(flow.Next(1'000, 60) == DeviceFlowAction::WAIT);

  ok1(flow.OnPoll(400, R"({"error":"authorization_pending"})", 1'005) ==
      DeviceFlowAction::WAIT);
  ok1(flow.wait_seconds == 5);
  ok1(flow.poll_interval_seconds == 5);

  ok1(flow.OnPoll(400,
                  R"({"detail":{"error":"authorization_pending"}})",
                  1'010) == DeviceFlowAction::WAIT);

  ok1(flow.OnPoll(400, R"({"error":"slow_down"})", 1'015) ==
      DeviceFlowAction::WAIT);
  ok1(flow.poll_interval_seconds == 10);
  ok1(flow.wait_seconds == 10);
  ok1(flow.OnPoll(400, R"({"error":"slow_down"})", 1'020) ==
      DeviceFlowAction::WAIT);
  ok1(flow.poll_interval_seconds == 15);

  ok1(flow.OnPoll(500, "not-json", 1'030) == DeviceFlowAction::RETRY);
  ok1(flow.pending.device_code == "dev");

  ok1(flow.OnPoll(200, kGranted, 2'000) == DeviceFlowAction::READY);
  ok1(flow.pending.device_code.empty());
  ok1(flow.token.access_token == "access-1");
  ok1(flow.token.refresh_token == "refresh-1");
  ok1(flow.access_expires_at == 2'000 + 864000);
  ok1(flow.Next(2'000, 60) == DeviceFlowAction::READY);
}

static void
TestDeniedAndExpired()
{
  DeviceFlow flow;
  ok1(flow.OnAuthorize(kAuthorize, 1'000));

  ok1(flow.OnPoll(400, R"({"error":"access_denied"})", 1'100) ==
      DeviceFlowAction::DENIED);
  ok1(flow.pending.device_code.empty());
  ok1(flow.Next(1'100, 60) == DeviceFlowAction::AUTHORIZE);

  ok1(flow.OnAuthorize(kAuthorize, 1'200));
  ok1(flow.OnPoll(400, R"({"error":"expired_token"})", 1'300) ==
      DeviceFlowAction::RESTART);
  ok1(flow.Next(1'300, 60) == DeviceFlowAction::AUTHORIZE);

  ok1(flow.OnAuthorize(kAuthorize, 1'000));
  ok1(flow.Next(1'000 + 1800, 60) == DeviceFlowAction::RESTART);
}

static void
TestTerminalPollError()
{
  DeviceFlow flow;
  ok1(flow.OnAuthorize(kAuthorize, 1'000));

  /* a server error may pass; keep the code */
  ok1(flow.OnPoll(503, R"({"error":"temporarily_unavailable"})", 1'005) ==
      DeviceFlowAction::RETRY);
  ok1(flow.OnPoll(429, R"({"error":"rate_limited"})", 1'010) ==
      DeviceFlowAction::RETRY);
  ok1(flow.OnPoll(400, "{}", 1'015) == DeviceFlowAction::RETRY);
  ok1(flow.pending.device_code == "dev");

  ok1(flow.OnPoll(400, R"({"error":"invalid_grant"})", 1'020) ==
      DeviceFlowAction::AUTHORIZE);
  ok1(flow.pending.device_code.empty());
  ok1(flow.device_expires_at == 0);
  ok1(flow.Next(1'020, 60) == DeviceFlowAction::AUTHORIZE);

  ok1(flow.OnAuthorize(kAuthorize, 1'100));
  ok1(flow.OnPoll(401, R"({"error":"invalid_client"})", 1'105) ==
      DeviceFlowAction::AUTHORIZE);
  ok1(flow.pending.device_code.empty());
}

static void
TestPollBackoff()
{
  DeviceFlow flow;
  ok1(flow.OnAuthorize(kAuthorize, 1'000));
  ok1(flow.wait_seconds == 5);

  flow.OnPollFailed();
  ok1(flow.wait_seconds == 10);
  flow.OnPollFailed();
  ok1(flow.wait_seconds == 20);
  flow.OnPollFailed();
  flow.OnPollFailed();
  ok1(flow.wait_seconds == 60);
  flow.OnPollFailed();
  ok1(flow.wait_seconds == 60);
  ok1(flow.poll_interval_seconds == 5);

  /* the server answers again */
  ok1(flow.OnPoll(400, R"({"error":"authorization_pending"})", 1'200) ==
      DeviceFlowAction::WAIT);
  ok1(flow.wait_seconds == 5);

  ok1(flow.OnPoll(503, R"({"error":"temporarily_unavailable"})", 1'205) ==
      DeviceFlowAction::RETRY);
  flow.OnRetryAfter("30");
  ok1(flow.wait_seconds == 30);

  /* never shorter than the poll interval */
  flow.OnRetryAfter("1");
  ok1(flow.wait_seconds == 30);
  flow.OnRetryAfter("Wed, 21 Oct 2026 07:28:00 GMT");
  ok1(flow.wait_seconds == 30);
  flow.OnRetryAfter("-5");
  ok1(flow.wait_seconds == 30);
  flow.OnRetryAfter("");
  ok1(flow.wait_seconds == 30);
  flow.OnRetryAfter("86400");
  ok1(flow.wait_seconds == Net::Client::Auth::kMaxRetryAfterSeconds);
}

static void
TestRefresh()
{
  DeviceFlow flow;
  ok1(flow.OnAuthorize(kAuthorize, 1'000));
  ok1(flow.OnPoll(200, kGranted, 2'000) == DeviceFlowAction::READY);

  const uint32_t margin = 24u * 60u * 60u;
  const uint32_t inside = flow.access_expires_at - margin;
  ok1(flow.Next(inside, margin) == DeviceFlowAction::REFRESH);
  ok1(flow.Next(inside - 1, margin) == DeviceFlowAction::READY);

  ok1(flow.OnRefresh(200,
                     R"({"token_type":"Bearer","access_token":"access-2",)"
                     R"("expires_in":864000,"refresh_token":"refresh-2"})",
                     3'000) == DeviceFlowAction::READY);
  ok1(flow.token.access_token == "access-2");
  ok1(flow.token.refresh_token == "refresh-2");
  ok1(flow.access_expires_at == 3'000 + 864000);

  ok1(flow.OnRefresh(401, R"({"error":"invalid_grant"})", 4'000) ==
      DeviceFlowAction::AUTHORIZE);
  ok1(flow.token.refresh_token.empty());
  ok1(flow.token.access_token == "access-2");

  flow.token.refresh_token = "refresh-2";
  ok1(flow.OnRefresh(400, R"({"error":"invalid_request"})", 4'050) ==
      DeviceFlowAction::RETRY);
  ok1(flow.token.refresh_token == "refresh-2");

  flow.token.refresh_token = "refresh-2";
  ok1(flow.OnRefresh(500, R"({"error":"unavailable"})", 4'100) ==
      DeviceFlowAction::RETRY);
  ok1(flow.token.refresh_token == "refresh-2");

  ok1(flow.OnRefresh(200, R"({"access_token":"access-3","expires_in":10})",
                     5'000) == DeviceFlowAction::READY);
  ok1(flow.token.refresh_token.empty());
  ok1(flow.Next(5'000, 60) == DeviceFlowAction::READY);
  ok1(flow.Next(5'010, 60) == DeviceFlowAction::AUTHORIZE);
}

static void
TestForms()
{
  /* Keep '%' out of ok1() expressions: tap prints them with printf. */
  const std::string authorize = Net::Client::Auth::DeviceAuthorizeForm(
    "xcsoar", "upload declare copilot:layers");
  const std::string authorize_expected =
    "client_id=xcsoar&scope=upload+declare+copilot%3Alayers";
  ok1(authorize == authorize_expected);

  const std::string poll =
    Net::Client::Auth::DevicePollForm("xcsoar", "abc+def");
  const std::string poll_expected =
    "client_id=xcsoar&"
    "grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code&"
    "device_code=abc%2Bdef";
  ok1(poll == poll_expected);

  const std::string refresh =
    Net::Client::Auth::RefreshForm("xcsoar", "refresh token");
  const std::string refresh_expected =
    "client_id=xcsoar&grant_type=refresh_token&"
    "refresh_token=refresh+token";
  ok1(refresh == refresh_expected);

  const std::string revoke =
    Net::Client::Auth::RevokeForm("xcsoar", "refresh/1", "refresh_token");
  const std::string revoke_expected =
    "client_id=xcsoar&token=refresh%2F1&"
    "token_type_hint=refresh_token";
  ok1(revoke == revoke_expected);
}

static void
TestErrorText()
{
  using Net::Client::Auth::ErrorText;

  ok1(ErrorText(R"({"error":"invalid_client"})") == "invalid_client");
  ok1(ErrorText(R"({"error":"invalid_client",)"
                R"("error_description":"Client authentication failed."})") ==
      "Client authentication failed.");
  ok1(ErrorText(R"({"error":"invalid_client","error_description":""})") ==
      "invalid_client");
  ok1(ErrorText(R"({"error":"invalid_client","error_description":7})") ==
      "invalid_client");
  ok1(ErrorText(R"({"error":{"message":"No such pilot","code":"x"}})") ==
      "No such pilot");
  ok1(ErrorText(R"({"error":{"code":"not_found"}})") == "not_found");
  ok1(ErrorText(R"({"error_description":"orphan"})").empty());
  ok1(ErrorText("not-json").empty());
}

static void
TestAccountSavePolicy()
{
  using WeGlide::AccessTokenUsableAt;
  using WeGlide::AccountToken;
  using WeGlide::RefreshOutcome;
  using WeGlide::ShouldSaveRefreshedAccount;

  ok1(!ShouldSaveRefreshedAccount(RefreshOutcome::UNCHANGED, "r1", "r1"));
  ok1(ShouldSaveRefreshedAccount(RefreshOutcome::UPDATED, "r1", "r1"));
  ok1(!ShouldSaveRefreshedAccount(RefreshOutcome::UPDATED, "r2", "r1"));
  ok1(ShouldSaveRefreshedAccount(RefreshOutcome::FAILED, "r1", "r1"));
  ok1(!ShouldSaveRefreshedAccount(RefreshOutcome::FAILED, "r2", "r1"));
  ok1(ShouldSaveRefreshedAccount(RefreshOutcome::UNCHANGED, "r1", "r1",
                                true));
  ok1(!ShouldSaveRefreshedAccount(RefreshOutcome::UNCHANGED, "r2", "r1",
                                 true));

  AccountToken account;
  ok1(!AccessTokenUsableAt(account, 100));
  account.access_token = "access";
  ok1(AccessTokenUsableAt(account, 100));
  account.access_expires_at = 100;
  ok1(!AccessTokenUsableAt(account, 100));
  ok1(AccessTokenUsableAt(account, 99));

  using WeGlide::HasLoginAt;
  account = {};
  ok1(!HasLoginAt(account, 100));
  account.access_token = "access";
  ok1(HasLoginAt(account, 100));
  account.access_expires_at = 100;
  ok1(!HasLoginAt(account, 100));
  account.refresh_token = "refresh";
  ok1(HasLoginAt(account, 100));
}

int
main()
{
  plan_tests(25 + 9 + 12 + 16 + 19 + 19 + 8);
  TestAuthorizeAndPoll();
  TestDeniedAndExpired();
  TestTerminalPollError();
  TestPollBackoff();
  TestRefresh();
  TestForms();
  TestErrorText();
  TestAccountSavePolicy();
  return exit_status();
}
