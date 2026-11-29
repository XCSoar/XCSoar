// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "DownloadTask.hpp"
#include "Error.hpp"
#include "Settings.hpp"
#include "Task/Ordered/OrderedTask.hpp"
#include "Task/Deserialiser.hpp"
#include "XML/DataNodeXML.hpp"
#include "XML/Node.hpp"
#include "XML/Parser.hpp"
#include "net/http/Progress.hpp"
#include "lib/curl/CoStreamRequest.hxx"
#include "lib/curl/Easy.hxx"
#include "lib/curl/Setup.hxx"
#include "lib/curl/Slist.hxx"
#include "lib/fmt/RuntimeError.hxx"
#include "lib/fmt/ToBuffer.hxx"
#include "io/StringOutputStream.hxx"

#include <boost/json.hpp>

#include <stdexcept>
#include <string>

using std::string_view_literals::operator""sv;

namespace WeGlide {

static Co::Task<std::unique_ptr<OrderedTask>>
DownloadTask(CurlGlobal &curl, CurlEasy easy,
             std::string authorization,
             const TaskBehaviour &task_behaviour,
             const Waypoints *waypoints,
             ProgressListener &progress)
{
  Curl::Setup(easy);
  CurlSlist headers;
  if (!authorization.empty()) {
    headers.Append(authorization.c_str());
    easy.SetRequestHeaders(headers.Get());
  }
  const Net::ProgressAdapter progress_adapter{easy, progress};

  StringOutputStream sos;
  const auto response =
    co_await Curl::CoStreamRequest(curl, std::move(easy), sos);

  if (const auto i = response.headers.find("content-type"sv);
      i != response.headers.end() && i->second == "application/json"sv) {
    /* on error, WeGlide returns a JSON document, and if a user does
       not have a declared task (or if the user does not exist), it
       returns a JSON "null" value */
    if (response.status == 200)
      co_return nullptr;

    throw ResponseToException(response.status,
                              boost::json::parse(sos.GetValue()));
  }

  if (response.status != 200)
    throw FmtRuntimeError("WeGlide status {}", response.status);

  /* XCSoar task files are returned with
     "Content-Type:application/octet-stream", and we could verify
     that, but it's not the correct MIME type, and may change
     eventually, so let's just ignore the Content-Type for now and
     hope the XML parser catches syntax errors */

  const auto xml_node = XML::ParseString(sos.GetValue());
  const ConstDataNodeXML data_node{xml_node};

  auto task = std::make_unique<OrderedTask>(task_behaviour);
  LoadTask(*task, data_node, waypoints);
  co_return task;
}

Co::Task<std::unique_ptr<OrderedTask>>
DownloadTask(CurlGlobal &curl, const WeGlideSettings &settings,
             uint_least64_t task_id,
             const TaskBehaviour &task_behaviour,
             const Waypoints *waypoints,
             ProgressListener &progress,
             std::string_view access_token)
{
  const auto url = FmtBuffer<256>("{}/task/{}?cup=false&tsk=true",
                                  settings.default_url, task_id);
  std::string authorization;
  if (!access_token.empty()) {
    authorization = "Authorization: Bearer ";
    authorization.append(access_token);
  }
  return DownloadTask(curl, CurlEasy{url}, std::move(authorization),
                      task_behaviour, waypoints,
                      progress);
}

Co::Task<std::unique_ptr<OrderedTask>>
DownloadDeclaredTask(CurlGlobal &curl, const WeGlideSettings &settings,
                     const TaskBehaviour &task_behaviour,
                     const Waypoints *waypoints,
                     ProgressListener &progress,
                     std::string_view access_token,
                     uint32_t user_id)
{
  const uint32_t id = user_id != 0 ? user_id : settings.pilot_id;
  if (id == 0)
    throw std::runtime_error{"No WeGlide user id"};

  const auto url = FmtBuffer<256>("{}/task/declaration/{}?cup=false&tsk=true",
                                  settings.default_url, id);
  std::string authorization;
  if (!access_token.empty()) {
    authorization = "Authorization: Bearer ";
    authorization.append(access_token);
  }
  return DownloadTask(curl, CurlEasy{url}, std::move(authorization),
                      task_behaviour, waypoints,
                      progress);
}

} // namespace WeGlide
