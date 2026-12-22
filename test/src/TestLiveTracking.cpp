// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Tracking/LiveTrack24/Protocol.hpp"
#include "Tracking/Loctome/Protocol.hpp"
#include "Geo/GeoPoint.hpp"
#include "TestUtil.hpp"

/* The logic that LiveTrack24 and Loctome share, and the requests of
   both services. */

using namespace LiveTracking;

/* The test vector from the LiveTracking API v2 manual. */
static void
TestToken()
{
  ok1(MakeToken("thisIsMyPass", 605419896, "This-Is-An-App-Secret") ==
      "xjFqBpRZR2trZltB5C2pRg");

  /* the password is case-insensitive */
  ok1(MakeToken("THISISMYPASS", 605419896, "This-Is-An-App-Secret") ==
      "xjFqBpRZR2trZltB5C2pRg");

  /* another session gives another token */
  ok1(MakeToken("thisIsMyPass", 0, "This-Is-An-App-Secret") !=
      "xjFqBpRZR2trZltB5C2pRg");
}

static void
TestParseReply()
{
  auto reply = ParseReply("0;OK\n12345\n");
  ok1(reply && reply->IsOK() && reply->message == "OK" &&
      reply->data == "12345");

  reply = ParseReply("0;OK\r\n12345\r\n");
  ok1(reply && reply->message == "OK" && reply->data == "12345");

  reply = ParseReply("0;OK");
  ok1(reply && reply->IsOK() && reply->data.empty());

  reply = ParseReply("22;Wrong password");
  ok1(reply && reply->code == 22 && !reply->IsOK() &&
      reply->message == "Wrong password");

  reply = ParseReply("14;Too many requests");
  ok1(reply && reply->IsRateLimited() && !reply->IsOK());
  ok1(!ParseReply("0;OK")->IsRateLimited());

  ok1(!ParseReply(""));
  ok1(!ParseReply("<html>Just a moment...</html>"));
  ok1(!ParseReply(";OK"));
  ok1(!ParseReply("x;OK"));
}

static void
TestEscape()
{
  /* keep '%' out of ok1() expressions: tap prints them with printf */
  const char *const expected = "a%20b%3Ac%2F%C3%A4-._~";
  ok1(Escape("a b:c/\xc3\xa4-._~") == expected);
  ok1(Escape("").empty());
}

static constexpr AppInfo app{"KEY", "7.47", "xcsoar"};

static const GeoPoint munich{Angle::Degrees(11.5), Angle::Degrees(48.25)};
static const GeoPoint santiago{Angle::Degrees(-70.25), Angle::Degrees(-33.5)};

static Session
MakeSession()
{
  Session session;
  session.id = 123;
  session.user = 45;
  session.token = "T-_";
  session.username = "a b";
  return session;
}

static void
TestLiveTrack24()
{
  using namespace LiveTrack24;

  const Service &service = GetService();
  ok1(service.name == "LiveTrack24" && !service.post);

  /* keep '%' out of ok1() expressions: tap prints them with printf */
  const std::string login = LoginPath(app, "tok", "a b:c");
  const char *const login_expected =
    "/api/t/lt/getUserID/KEY/7.47/xcsoar/0/0/tok/a%20b%3Ac";
  ok1(login == login_expected);

  Session session = MakeSession();

  const Fix fix{
    std::chrono::system_clock::from_time_t(1700000000),
    munich, 500, 90, 270,
  };

  const TrackInfo info{VehicleType::GLIDER, "ASW 20", "XCSoar"};
  const std::string first = TrackPath(app, session, 1, fix, &info);
  const char *const first_expected =
    "/api/t/lt/track/KEY/7.47/xcsoar/123/45/T-_/0/99/1/1700000000/"
    "48.250000/11.500000/500/90/270/8:ASW%2020:XCSoar";
  ok1(first == first_expected);

  ok1(TrackPath(app, session, 2, fix, nullptr) ==
      "/api/t/lt/track/KEY/7.47/xcsoar/123/45/T-_/0/99/2/1700000000/"
      "48.250000/11.500000/500/90/270");

  const Fix south{
    std::chrono::system_clock::from_time_t(1700000000),
    santiago, -3, 0, 0,
  };
  ok1(TrackPath(app, session, 3, south, nullptr) ==
      "/api/t/lt/track/KEY/7.47/xcsoar/123/45/T-_/0/99/3/1700000000/"
      "-33.500000/-70.250000/-3/0/0");

  ok1(TrackEndPath(app, session, 7, TrackEndStatus::EVERYTHING_OK) ==
      "/api/t/lt/trackEnd/KEY/7.47/xcsoar/123/45/T-_/0/99/7/0/1");

  session.privacy = 2;
  ok1(TrackEndPath(app, session, 8, TrackEndStatus::EVERYTHING_OK) ==
      "/api/t/lt/trackEnd/KEY/7.47/xcsoar/123/45/T-_/2/99/8/0/1");

  ok1(TrackEndPath(app, session, 9, TrackEndStatus::HELP_SERIOUS_INJURY) ==
      "/api/t/lt/trackEnd/KEY/7.47/xcsoar/123/45/T-_/2/99/9/4/1");
}

static void
TestLoctome()
{
  using namespace Loctome;

  const Service &service = GetService();
  ok1(service.name == "Loctome" && service.post);

  const std::string login = LoginBody(app, "tok", "a b:c");
  const char *const login_expected =
    "action=login&app_key=KEY&app_version=7.47&device_id=xcsoar&"
    "session_id=0&token=tok&username=a%20b%3Ac";
  ok1(login == login_expected);

  Session session = MakeSession();

  const Fix fix{
    std::chrono::system_clock::from_time_t(1700000000),
    munich, 500, 90, 270,
  };

  /* the first packet is track_start and describes the vehicle */
  const TrackInfo info{VehicleType::GLIDER, "ASW 20", "XCSoar"};
  const char *const first_expected =
    "action=track_start&app_key=KEY&app_version=7.47&device_id=xcsoar&"
    "session_id=123&username=a%20b&token=T-_&privacy=0&profile=99&"
    "packet_id=1&timestamp=1700000000&latitude=48.250000&"
    "longitude=11.500000&altitude=500&speed=90&course=270&"
    "vehicle_type=8&vehicle_name=ASW%2020&device_model=XCSoar";
  ok1(TrackBody(app, session, 1, fix, &info) == first_expected);

  const char *const next_expected =
    "action=track&app_key=KEY&app_version=7.47&device_id=xcsoar&"
    "session_id=123&username=a%20b&token=T-_&privacy=0&profile=99&"
    "packet_id=2&timestamp=1700000000&latitude=48.250000&"
    "longitude=11.500000&altitude=500&speed=90&course=270";
  ok1(TrackBody(app, session, 2, fix, nullptr) == next_expected);

  const Fix south{
    std::chrono::system_clock::from_time_t(1700000000),
    santiago, -3, 0, 0,
  };
  const char *const south_expected =
    "action=track&app_key=KEY&app_version=7.47&device_id=xcsoar&"
    "session_id=123&username=a%20b&token=T-_&privacy=0&profile=99&"
    "packet_id=3&timestamp=1700000000&latitude=-33.500000&"
    "longitude=-70.250000&altitude=-3&speed=0&course=0";
  ok1(TrackBody(app, session, 3, south, nullptr) == south_expected);

  session.privacy = 2;
  const char *const end_expected =
    "action=track_end&app_key=KEY&app_version=7.47&device_id=xcsoar&"
    "session_id=123&username=a%20b&token=T-_&privacy=2&profile=99&"
    "packet_id=9&status=4&submit=1";
  ok1(TrackEndBody(app, session, 9, TrackEndStatus::HELP_SERIOUS_INJURY) ==
      end_expected);
}

int
main()
{
  plan_tests(3 + 10 + 2 + 8 + 6);

  TestToken();
  TestParseReply();
  TestEscape();
  TestLiveTrack24();
  TestLoctome();

  return exit_status();
}
