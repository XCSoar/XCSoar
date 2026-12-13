// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DeviceSignIn.hpp"

#include "Dialogs/CoFunctionDialog.hpp"
#include "Dialogs/Error.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/WidgetDialog.hpp"
#include "Language/Language.hpp"
#include "Operation/PluggableOperationEnvironment.hpp"
#include "UIGlobals.hpp"
#include "Widget/RichTextWidget.hpp"
#include "co/Task.hxx"
#include "lib/curl/CoRequest.hxx"
#include "lib/curl/Easy.hxx"
#include "lib/curl/Global.hxx"
#include "lib/curl/Handler.hxx"
#include "lib/curl/Request.hxx"
#include "lib/curl/Setup.hxx"
#include "lib/curl/Slist.hxx"
#include "net/http/Init.hpp"
#include "system/OpenLink.hpp"
#include "ui/event/Notify.hpp"
#include "time/SystemClock.hxx"
#include "ui/event/PeriodicTimer.hpp"
#include "util/SpanCast.hxx"

#ifdef HAVE_ZXING
#include "QR/QRCode.hpp"
#include "Renderer/QRCodeRenderer.hpp"
#include "Screen/Layout.hpp"
#include "Widget/DrawWidget.hpp"
#include "Widget/TwoWidgets.hpp"
#include "ui/canvas/Canvas.hpp"
#endif

#include <chrono>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#ifdef HAVE_ZXING

/** QR pane, in control heights. TwoWidgets needs a non-zero minimum. */
static constexpr unsigned kCodePaneControls = 4;

/** QR pane. A non-zero minimum lets TwoWidgets give it the spare space. */
class SignInCodeWidget final : public DrawWidget {
public:
  using DrawWidget::DrawWidget;

  PixelSize GetMinimumSize() const noexcept override {
    const unsigned side =
      Layout::GetMinimumControlHeight() * kCodePaneControls;
    return {side, side};
  }
};

static std::unique_ptr<Widget>
MakeCodeWidget(const QRSymbol &symbol, const MaskedIcon *mark)
{
  return std::make_unique<SignInCodeWidget>(
    [&symbol, mark](Canvas &canvas, const PixelRect &rc) {
      canvas.Clear(COLOR_WHITE);
      if (symbol.IsValid())
        DrawQRSymbol(canvas, rc, symbol, mark);
    });
}

#endif

/**
 * POST a form. The body and the Content-Type list stay in this
 * frame until the transfer finishes: curl does not copy them.
 */
static Co::Task<std::pair<unsigned, std::string>>
PostForm(CurlGlobal &curl, std::string url, std::string body)
{
  CurlEasy easy{url.c_str()};
  Curl::Setup(easy);
  easy.SetTimeout(Net::Client::Auth::kHttpTimeoutSeconds);
  easy.SetPost();
  easy.SetRequestBody(body);

  CurlSlist headers;
  headers.Append("Content-Type: application/x-www-form-urlencoded");
  easy.SetRequestHeaders(headers.Get());

  auto response = co_await Curl::CoRequest(curl, std::move(easy));
  co_return std::pair{response.status, std::move(response.body)};
}

/**
 * One device-code poll at a time while the code dialog is open.
 *
 * The transfer lives here, not in a coroutine frame. Closing the
 * dialog stops it before the form or the body string are destroyed.
 */
namespace {

struct SignInPoll final : CurlResponseHandler
{
  const char *token_url = nullptr;
  std::string_view client_id;
  Net::Client::Auth::DeviceFlow flow;

  std::string form;
  CurlSlist headers;
  std::unique_ptr<CurlRequest> request;

  unsigned status = 0;
  std::string retry_after;
  std::string body;
  std::exception_ptr error;

  /** Why the latest poll got no response; null if it got one. */
  std::exception_ptr last_error;

  bool closed = false;
  bool signed_in = false;
  bool denied = false;
  bool expired = false;
  bool failed = false;

  /** What the server said when it refused the device code. */
  std::string failure;

  WidgetDialog *dialog = nullptr;
  UI::Notify *notify = nullptr;
  UI::PeriodicTimer *timer = nullptr;

  void OnHeaders(unsigned _status, Curl::Headers &&headers) override
  {
    status = _status;
    if (const auto i = headers.find("retry-after"); i != headers.end())
      retry_after = std::move(i->second);
  }

  void OnData(std::span<const std::byte> data) override
  {
    body.append(ToStringView(data));
  }

  void OnEnd() override
  {
    if (notify != nullptr)
      notify->SendNotification();
  }

  void OnError(std::exception_ptr failure) noexcept override
  {
    error = std::move(failure);
    if (notify != nullptr)
      notify->SendNotification();
  }

  void Stop() noexcept
  {
    if (request == nullptr)
      return;
    request->StopIndirect();
    request.reset();
  }

  void Expire() noexcept
  {
    expired = true;
    if (timer != nullptr)
      timer->Cancel();
    if (dialog != nullptr)
      dialog->SetModalResult(mrCancel);
  }

  void Start() noexcept
  {
    if (closed || request != nullptr || flow.pending.device_code.empty())
      return;

    if (flow.Next(UnixNow(), 0) ==
        Net::Client::Auth::DeviceFlowAction::RESTART) {
      Expire();
      return;
    }

    try {
      form = Net::Client::Auth::DevicePollForm(client_id,
                                              flow.pending.device_code);

      CurlEasy easy{token_url};
      Curl::Setup(easy);
      easy.SetTimeout(Net::Client::Auth::kHttpTimeoutSeconds);
      easy.SetPost();
      easy.SetRequestBody(form);

      headers.Clear();
      headers.Append("Content-Type: application/x-www-form-urlencoded");
      easy.SetRequestHeaders(headers.Get());

      status = 0;
      retry_after.clear();
      body.clear();
      error = nullptr;
      request = std::make_unique<CurlRequest>(*Net::curl, std::move(easy),
                                             *this);
      request->StartIndirect();
    } catch (...) {
      error = std::current_exception();
      request.reset();
      if (notify != nullptr)
        notify->SendNotification();
    }
  }

  void Schedule() noexcept
  {
    if (timer == nullptr)
      return;

    unsigned seconds = flow.wait_seconds;
    if (seconds == 0)
      seconds = flow.poll_interval_seconds;
    if (seconds == 0)
      seconds = Net::Client::Auth::kDefaultPollIntervalSeconds;

    timer->Schedule(std::chrono::seconds{seconds});
  }

  void OnUi() noexcept
  {
    request.reset();

    if (closed || dialog == nullptr)
      return;

    if (error) {
      /* The device code is still good, and the pilot may be
         approving it right now on another device: ask again later
         instead of throwing the code away. */
      last_error = std::exchange(error, nullptr);
      flow.OnPollFailed();
      Schedule();
      return;
    }

    last_error = nullptr;

    using Net::Client::Auth::DeviceFlowAction;
    const auto action = flow.OnPoll(status, body, UnixNow());
    flow.OnRetryAfter(retry_after);

    switch (action) {
    case DeviceFlowAction::READY:
      signed_in = true;
      /* mrOK would ask the page to save and stay open if it refused. */
      dialog->Hide();
      dialog->WndForm::SetModalResult(mrOK);
      break;

    case DeviceFlowAction::DENIED:
      denied = true;
      dialog->SetModalResult(mrCancel);
      break;

    case DeviceFlowAction::RESTART:
      Expire();
      break;

    case DeviceFlowAction::AUTHORIZE:
      failed = true;
      failure = Net::Client::Auth::ErrorText(body);
      dialog->SetModalResult(mrCancel);
      break;

    case DeviceFlowAction::WAIT:
    case DeviceFlowAction::RETRY:
      Schedule();
      break;

    case DeviceFlowAction::REFRESH:
      break;
    }
  }
};

} // namespace

std::optional<Net::Client::Auth::DeviceFlow>
RunDeviceSignIn(const char *service, const char *token_url,
                std::string_view client_id, std::string authorize_url,
                std::string authorize_form,
                const MaskedIcon *mark) noexcept
{
  if (Net::curl == nullptr) {
    ShowMessageBox(_("Error"), service, MB_OK);
    return std::nullopt;
  }

  std::optional<std::pair<unsigned, std::string>> started;
  try {
    PluggableOperationEnvironment env;
    started = ShowCoFunctionDialog(
      UIGlobals::GetMainWindow(),
      UIGlobals::GetDialogLook(),
      _("Connecting..."),
      PostForm(*Net::curl, std::move(authorize_url),
               std::move(authorize_form)),
      &env);
  } catch (...) {
    ShowError(std::current_exception(), service);
    return std::nullopt;
  }

  if (!started)
    return std::nullopt;

  SignInPoll poll;
  poll.token_url = token_url;
  poll.client_id = client_id;
  if (started->first != 200 ||
      !poll.flow.OnAuthorize(started->second, UnixNow())) {
    const auto message = Net::Client::Auth::ErrorText(started->second);
    ShowMessageBox(message.empty() ? _("Error") : message.c_str(),
                   service, MB_OK);
    return std::nullopt;
  }

  const std::string url =
    poll.flow.pending.verification_uri_complete.empty()
      ? poll.flow.pending.verification_uri
      : poll.flow.pending.verification_uri_complete;

  std::string text = "# ";
  text += poll.flow.pending.user_code;
  text += "\n\n";
  text += url;

#ifndef HAVE_ZXING
  (void)mark;
#endif

  const DialogLook &look = UIGlobals::GetDialogLook();
  std::unique_ptr<Widget> body =
    std::make_unique<RichTextWidget>(look, text.c_str());

#ifdef HAVE_ZXING
  QRSymbol symbol;
  try {
    symbol = EncodeQRCode(url);
  } catch (...) {
    symbol = {};
  }
  if (symbol.IsValid())
    body = std::make_unique<TwoWidgets>(MakeCodeWidget(symbol, mark),
                                        std::move(body));
#endif

  WidgetDialog dialog(WidgetDialog::Full{},
                      UIGlobals::GetMainWindow(),
                      look,
                      service,
                      body.release());
  dialog.AddButton(_("Open"), [&url]() { OpenLink(url.c_str()); });
  dialog.AddButton(_("Close"), mrCancel);
  poll.dialog = &dialog;

  UI::Notify notify{[&poll]() noexcept { poll.OnUi(); }};
  poll.notify = &notify;

  UI::PeriodicTimer timer{[&poll]() noexcept {
    if (poll.timer != nullptr)
      poll.timer->Cancel();
    poll.Start();
  }};
  poll.timer = &timer;

  poll.Schedule();
  dialog.ShowModal();
  dialog.Hide();

  poll.closed = true;
  timer.Cancel();
  poll.Stop();

  if (poll.signed_in)
    return std::move(poll.flow);

  if (poll.expired && poll.last_error)
    /* the code expired while the server was out of reach */
    ShowError(poll.last_error, service);
  else if (poll.denied)
    ShowMessageBox(_("Sign-in was denied."), service, MB_OK);
  else if (poll.expired)
    ShowMessageBox(C_("Status", "Expired"), service, MB_OK);
  else if (poll.failed)
    ShowMessageBox(poll.failure.empty() ? _("Error") : poll.failure.c_str(),
                   service, MB_OK);

  return std::nullopt;
}
