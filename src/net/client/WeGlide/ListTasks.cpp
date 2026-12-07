// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ListTasks.hpp"
#include "Account.hpp"
#include "Error.hpp"
#include "Settings.hpp"
#include "json/ParserOutputStream.hxx"
#include "net/http/Progress.hpp"
#include "lib/curl/CoStreamRequest.hxx"
#include "lib/curl/Easy.hxx"
#include "lib/curl/Setup.hxx"
#include "lib/curl/Slist.hxx"
#include "lib/fmt/ToBuffer.hxx"
#include "Language/Language.hpp"
#include "co/Task.hxx"
#include "util/Macros.hpp"

#include <boost/json.hpp>

using std::string_view_literals::operator""sv;

namespace WeGlide {

const char *
ToString(TaskKind kind) noexcept
{
  /* indexed by TaskKind; checked against COUNT below.  Untranslated
     here: this library must not depend on gettext; the UI translates
     the label. */
  static constexpr const char *const names[] = {
    "",
    N_("Free"),
    N_("Free (4 TP)"),
    N_("Straight line"),
    N_("Triangle"),
    N_("Quadrilateral"),
    /* reuse the existing "Out and return" catalog entry */
    N_("Out and return"),
    N_("Multi-triangle"),
    N_("Multi-quadrilateral"),
  };

  static_assert(ARRAY_SIZE(names) == unsigned(TaskKind::COUNT));

  const auto i = unsigned(kind);
  return i < ARRAY_SIZE(names) ? names[i] : "";
}

TaskKind
ParseTaskKind(std::string_view kind) noexcept
{
  if (kind == "FR"sv)
    return TaskKind::FREE;
  else if (kind == "FR4"sv)
    return TaskKind::FREE4;
  else if (kind == "GL"sv)
    return TaskKind::STRAIGHT_LINE;
  else if (kind == "TR"sv)
    return TaskKind::TRIANGLE;
  else if (kind == "RT"sv)
    return TaskKind::QUADRILATERAL;
  else if (kind == "OR"sv)
    return TaskKind::OUT_AND_RETURN;
  else if (kind == "MTR"sv)
    return TaskKind::MULTI_TRIANGLE;
  else if (kind == "MRT"sv)
    return TaskKind::MULTI_QUADRILATERAL;
  else
    return TaskKind::UNKNOWN;
}

static std::vector<TurnpointInfo>
ParseTurnpoints(const boost::json::value &jv)
{
  std::vector<TurnpointInfo> turnpoints;

  if (!jv.is_array())
    return turnpoints;

  for (const auto &feature : jv.as_array()) {
    if (!feature.is_object())
      continue;

    const auto &obj = feature.as_object();

    TurnpointInfo tp;

    if (auto p = obj.if_contains("properties"sv); p && p->is_object()) {
      const auto &props = p->as_object();

      if (auto n = props.if_contains("name"sv); n && n->is_string())
        tp.name = n->as_string();

      if (auto e = props.if_contains("elevation"sv); e && e->is_number())
        tp.elevation = e->to_number<int>();

      if (auto r = props.if_contains("radius"sv); r && r->is_number())
        tp.radius = r->to_number<double>() * 1000;
    }

    if (auto g = obj.if_contains("geometry"sv); g && g->is_object()) {
      const auto &geom = g->as_object();

      if (auto c = geom.if_contains("coordinates"sv); c && c->is_array()) {
        const auto &coords = c->as_array();
        if (coords.size() >= 2) {
          tp.longitude = coords[0].to_number<double>();
          tp.latitude = coords[1].to_number<double>();
        }
      }
    }

    turnpoints.push_back(std::move(tp));
  }

  return turnpoints;
}

static std::vector<ScoreEntry>
ParseScores(const boost::json::value &jv)
{
  std::vector<ScoreEntry> scores;

  if (!jv.is_array())
    return scores;

  for (const auto &entry : jv.as_array()) {
    if (!entry.is_object())
      continue;

    const auto &obj = entry.as_object();

    ScoreEntry se;

    if (auto u = obj.if_contains("user"sv); u && u->is_object()) {
      if (auto n = u->as_object().if_contains("name"sv); n && n->is_string())
        se.user_name = n->as_string();
    }

    if (auto p = obj.if_contains("points"sv); p && p->is_number())
      se.points = p->to_number<double>();

    if (auto s = obj.if_contains("speed"sv); s && s->is_number())
      se.speed = s->to_number<double>();

    scores.push_back(std::move(se));
  }

  return scores;
}

static auto
tag_invoke(boost::json::value_to_tag<TaskInfo>,
           const boost::json::value &jv)
{
  const auto &json = jv.as_object();

  TaskInfo info;
  info.id = json.at("id").to_number<uint_least64_t>();
  info.name = json.at("name").as_string();

  if (auto u = json.if_contains("user"sv); u && u->is_object()) {
    if (auto n = u->as_object().if_contains("name"sv); n && n->is_string())
      info.user_name = n->as_string();
  }

  // convert km to m
  info.distance = json.at("distance").to_number<double>() * 1000;

  if (auto k = json.if_contains("kind"sv); k && k->is_string())
    info.kind = ParseTaskKind(k->as_string());

  if (auto r = json.if_contains("ruleset"sv); r && r->is_string())
    info.ruleset = r->as_string();

  if (auto t = json.if_contains("token"sv); t && t->is_string())
    info.token = t->as_string();

  if (auto sd = json.if_contains("scoring_date"sv); sd && sd->is_string())
    info.scoring_date = sd->as_string();

  if (auto pf = json.if_contains("point_features"sv))
    info.turnpoints = ParseTurnpoints(*pf);

  if (auto ts = json.if_contains("task_score"sv))
    info.scores = ParseScores(*ts);

  return info;
}

static Co::Task<std::vector<TaskInfo>>
FetchTaskList(CurlGlobal &curl, CurlEasy easy,
              std::string authorization,
              ProgressListener &progress)
{
  Curl::Setup(easy);
  CurlSlist headers;
  ApplyAuthorization(easy, headers, authorization);
  const Net::ProgressAdapter progress_adapter{easy, progress};

  Json::ParserOutputStream parser;
  const auto response =
    co_await Curl::CoStreamRequest(curl, std::move(easy), parser);
  auto body = parser.Finish();

  if (response.status != 200)
    throw ResponseToException(response.status, body);

  co_return boost::json::value_to<std::vector<TaskInfo>>(body);
}

Co::Task<std::vector<TaskInfo>>
ListTasksByUser(CurlGlobal &curl, const WeGlideSettings &settings,
                uint_least64_t user_id,
                ProgressListener &progress,
                std::string_view access_token)
{
  return FetchTaskList(curl,
                       CurlEasy{FmtBuffer<256>("{}/task?user_id_in={}",
                                               settings.default_url,
                                               user_id)},
                       BearerHeader(access_token),
                       progress);
}

Co::Task<std::vector<TaskInfo>>
ListDeclaredTasks(CurlGlobal &curl, const WeGlideSettings &settings,
                  ProgressListener &progress)
{
  return FetchTaskList(curl,
                       CurlEasy{FmtBuffer<256>("{}/task/declaration",
                                               settings.default_url)},
                       {},
                       progress);
}

Co::Task<std::vector<TaskInfo>>
ListDailyCompetitions(CurlGlobal &curl, const WeGlideSettings &settings,
                      ProgressListener &progress)
{
  return FetchTaskList(curl,
                       CurlEasy{FmtBuffer<256>("{}/task/competitions/today",
                                               settings.default_url)},
                       {},
                       progress);
}

Co::Task<std::vector<TaskInfo>>
ListRecentTaskScores(CurlGlobal &curl, const WeGlideSettings &settings,
                     ProgressListener &progress)
{
  return FetchTaskList(curl,
                       CurlEasy{FmtBuffer<256>("{}/task/score/recent",
                                               settings.default_url)},
                       {},
                       progress);
}

} // namespace WeGlide
