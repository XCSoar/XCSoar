// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Protocol.hpp"
#include "Geo/GeoPoint.hpp"

#include <fmt/format.h>

using std::string_view_literals::operator""sv;

namespace Loctome {

/** Collects the parameters of an application/x-www-form-urlencoded body. */
class FormBody {
  std::string body;

public:
  void Add(std::string_view name, std::string_view value) {
    if (!body.empty())
      body += '&';
    body += name;
    body += '=';
    body += Escape(value);
  }

  template<typename T>
  void AddNumber(std::string_view name, T value) {
    Add(name, fmt::format("{}", value));
  }

  void AddCoordinate(std::string_view name, double degrees) {
    Add(name, fmt::format("{:.6f}", degrees));
  }

  std::string Finish() noexcept {
    return std::move(body);
  }
};

/** What every request says about the application. */
static void
AddApp(FormBody &form, std::string_view action, const AppInfo &app)
{
  form.Add("action", action);
  form.Add("app_key", app.key);
  form.Add("app_version", app.version);
  form.Add("device_id", app.device_id);
}

std::string
LoginBody(const AppInfo &app, std::string_view token,
          std::string_view username)
{
  FormBody form;
  AddApp(form, "login"sv, app);

  /* the login has no session yet; the token is made with id 0 */
  form.AddNumber("session_id", 0);
  form.Add("token", token);
  form.Add("username", username);
  return form.Finish();
}

/* the vehicle is described by the app (profile 99) */
static constexpr unsigned PROFILE = 99;

static void
AddSession(FormBody &form, const Session &session, unsigned packet_id)
{
  form.AddNumber("session_id", session.id);
  form.Add("username", session.username);
  form.Add("token", session.token);
  form.AddNumber("privacy", session.privacy);
  form.AddNumber("profile", PROFILE);
  form.AddNumber("packet_id", packet_id);
}

std::string
TrackBody(const AppInfo &app, const Session &session, unsigned packet_id,
          const Fix &fix, const TrackInfo *info)
{
  FormBody form;
  AddApp(form, info != nullptr ? "track_start"sv : "track"sv, app);
  AddSession(form, session, packet_id);

  form.AddNumber("timestamp",
                 std::chrono::system_clock::to_time_t(fix.time));
  form.AddCoordinate("latitude", fix.location.latitude.Degrees());
  form.AddCoordinate("longitude", fix.location.longitude.Degrees());
  form.AddNumber("altitude", fix.altitude);
  form.AddNumber("speed", fix.speed);
  form.AddNumber("course", fix.course);

  if (info != nullptr) {
    form.AddNumber("vehicle_type", unsigned(info->category));
    form.Add("vehicle_name", info->vehicle_name);
    form.Add("device_model", info->device_model);
  }

  return form.Finish();
}

std::string
TrackEndBody(const AppInfo &app, const Session &session,
             unsigned packet_id, TrackEndStatus status)
{
  FormBody form;
  AddApp(form, "track_end"sv, app);
  AddSession(form, session, packet_id);
  form.AddNumber("status", unsigned(status));

  /* "1" is "submit the track" (sbm) */
  form.AddNumber("submit", 1);
  return form.Finish();
}

static constexpr Service SERVICE{
  "Loctome",
  "https://ts.loctome.com/xcsoar",
  true,
  LoginBody,
  TrackBody,
  TrackEndBody,
  "ak_live_25ed76a0b2c65f30d6232caed15105ab",
  "sk_live_a586f798f24fb5ff1e7029aa5cd18f283cbc13bae28278324498bbbc11625b58",
  true,
};

const Service &
GetService() noexcept
{
  return SERVICE;
}

} // namespace Loctome
