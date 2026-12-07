// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "UploadIGCFile.hpp"
#include "system/Path.hpp"

#ifdef HAVE_HTTP

#include "Account.hpp"
#include "UploadFlight.hpp"
#include "AircraftList.hpp"
#include "FlightData.hpp"
#include "Settings.hpp"
#include "Interface.hpp"
#include "UIGlobals.hpp"
#include "co/InvokeTask.hxx"
#include "Dialogs/Error.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/CoFunctionDialog.hpp"
#include "Formatter/TimeFormatter.hpp"
#include "json/ParserOutputStream.hxx"
#include "Language/Language.hpp"
#include "net/http/Init.hpp"
#include "Operation/PluggableOperationEnvironment.hpp"
#include "lib/fmt/RuntimeError.hxx"
#include "util/StaticString.hxx"

#include <fmt/format.h>

#include <cinttypes>

namespace WeGlide {

// UploadSuccessDialog is only a preliminary DialogBox to show the
// result of this upload
static void
UploadSuccessDialog(const FlightData &flight_data) noexcept
{
  // TODO: Create a real Dialog with fields in 'src/Dialogs/Cloud/weglide'!
  // With this Dialog insert the possibilty to update/patch the flight
  // f.e. copilot in double seater, scoring class, short comment and so on
  const auto uploaded_aircraft_name =
    flight_data.uploaded_aircraft_name.empty()
    ? "-"
    : flight_data.uploaded_aircraft_name.c_str();
  const auto display_string = fmt::format("{}: {}\n{}: {}\n{}: {} ({})\n"
                                             "{}: {} ({}) / {} ({})\n"
                                             "{}: {}, {}: {}",
    "Flight ID", flight_data.flight_id,
    _("Date"), flight_data.scoring_date.c_str(),
    _("Username"), flight_data.user.name.c_str(), flight_data.user.id,
    _("Plane"), flight_data.aircraft.name.c_str(), flight_data.aircraft.id,
    uploaded_aircraft_name, flight_data.uploaded_aircraft_id,
    _("Registration"), flight_data.registration.c_str(),
    _("Comp. ID"), flight_data.competition_id.c_str());

  ShowMessageBox(display_string.c_str(), _("WeGlide Upload"), MB_OK);
}

static Co::Task<boost::json::value>
UploadAuthorised(CurlGlobal &curl, const WeGlideSettings &settings,
                 AccountToken &account, RefreshResult &refresh,
                 uint32_t glider_id, Path igc_path,
                 ProgressListener &progress)
{
  try {
    refresh = co_await RefreshAccount(curl, account);
  } catch (...) {
    /* A timed-out refresh must not abort an upload whose access
       token is still inside its lifetime. */
    if (!AccessTokenUsable(account))
      throw;
  }
  auto upload = UploadFlight(curl, settings, glider_id, igc_path, progress,
                             account.access_token);
  co_return co_await upload;
}

static std::optional<FlightData>
UploadFile(Path igc_path)
{
  WeGlideSettings settings = CommonInterface::GetComputerSettings().weglide;
  uint32_t glider_id = CommonInterface::GetComputerSettings().plane
    .weglide_glider_type;

  if (glider_id == 0) {
    ShowMessageBox(_("Please set WeGlide Aircraft Type in Plane profile "
                     "before uploading."),
                   _("WeGlide Upload"), MB_OK | MB_ICONINFORMATION);
    return std::nullopt;
  }

  PluggableOperationEnvironment env;
  AccountToken account = LoadAccountToken();
  const std::string refresh_at_start = account.refresh_token;
  RefreshResult refresh;
  struct SaveAccount {
    AccountToken &account;
    const std::string &refresh_at_start;
    RefreshResult &refresh;
    ~SaveAccount() noexcept {
      CommitRefresh(account, refresh, refresh_at_start);
    }
  } save_account{account, refresh_at_start, refresh};

  auto value = ShowCoFunctionDialog(UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
                                    _("Upload Flight"),
                                    UploadAuthorised(*Net::curl, settings,
                                                     account, refresh,
                                                     glider_id, igc_path, env),
                                    &env);
  if (!value)
    return std::nullopt;

  // read the important data from json in a structure
  auto flight_data = ParseFlightData(*value);
  if (!flight_data)
    throw FmtRuntimeError("Unreadable WeGlide server reply");

  flight_data->uploaded_aircraft_id = glider_id;
  StaticString<96> long_name;
  if (LookupAircraftTypeName(glider_id, long_name))
    flight_data->uploaded_aircraft_name = long_name.c_str();
  else
    flight_data->uploaded_aircraft_name.clear();

  return flight_data;
}

bool
UploadIGCFile(Path igc_path) noexcept
try {
  auto flight_data = UploadFile(igc_path);
  if (!flight_data)
    /* cancelled by the user */
    return false;

  UploadSuccessDialog(*flight_data);
  return true;
} catch (...) {
  ShowError(std::current_exception(), _("Error"));
  return false;
}

} // namespace WeGlide

#else // !HAVE_HTTP

namespace WeGlide {

bool
UploadIGCFile(Path) noexcept
{
  return false;
}

} // namespace WeGlide

#endif
