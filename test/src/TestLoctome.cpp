// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Tracking/Loctome/Protocol.hpp"
#include "Geo/GeoPoint.hpp"
#include "TestUtil.hpp"

using namespace Loctome;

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

static constexpr AppInfo app{"KEY", "7.47", "xcsoar"};

static void
TestBodies()
{
  /* keep '%' out of ok1() expressions: tap prints them with printf */
  const std::string login = LoginBody(app, "tok", "a b:c");
  const char *const login_expected =
    "action=login&app_key=KEY&app_version=7.47&device_id=xcsoar"
    "&session_id=0&token=tok&username=a%20b%3Ac";
  ok1(login == login_expected);

  Session session;
  session.id = 123;
  session.user = 45;
  session.username = "a b:c";
  session.token = "T-_";

  const GeoPoint munich{Angle::Degrees(11.5), Angle::Degrees(48.25)};
  const Fix fix{
    std::chrono::system_clock::from_time_t(1700000000),
    munich, 500, 90, 270, 100,
  };

  /* the first point is a track_start and describes the vehicle */
  const TrackInfo info{VehicleType::GLIDER, "ASW 20", "XCSoar"};
  const std::string first = TrackBody(app, session, 1, fix, &info);
  const char *const first_expected =
    "action=track_start&app_key=KEY&app_version=7.47&device_id=xcsoar"
    "&session_id=123&username=a%20b%3Ac&token=T-_&privacy=0&profile=99"
    "&packet_id=1&timestamp=1700000000&latitude=48.250000"
    "&longitude=11.500000&altitude=500&speed=90&course=270"
    "&vehicle_type=100&vehicle_name=ASW%2020&device_model=XCSoar";
  ok1(first == first_expected);

  /* the next points are plain track requests */
  const std::string second = TrackBody(app, session, 2, fix, nullptr);
  const char *const second_expected =
    "action=track&app_key=KEY&app_version=7.47&device_id=xcsoar"
    "&session_id=123&username=a%20b%3Ac&token=T-_&privacy=0&profile=99"
    "&packet_id=2&timestamp=1700000000&latitude=48.250000"
    "&longitude=11.500000&altitude=500&speed=90&course=270"
    "&vehicle_type=100";
  ok1(second == second_expected);

  const GeoPoint santiago{Angle::Degrees(-70.25), Angle::Degrees(-33.5)};
  const Fix south{
    std::chrono::system_clock::from_time_t(1700000000),
    santiago, -3, 0, 0, 101,
  };
  const std::string third = TrackBody(app, session, 3, south, nullptr);
  const char *const third_expected =
    "action=track&app_key=KEY&app_version=7.47&device_id=xcsoar"
    "&session_id=123&username=a%20b%3Ac&token=T-_&privacy=0&profile=99"
    "&packet_id=3&timestamp=1700000000&latitude=-33.500000"
    "&longitude=-70.250000&altitude=-3&speed=0&course=0"
    "&vehicle_type=101";
  ok1(third == third_expected);

  const std::string end =
    TrackEndBody(app, session, 7, TrackEndStatus::EVERYTHING_OK);
  const char *const end_expected =
    "action=track_end&app_key=KEY&app_version=7.47&device_id=xcsoar"
    "&session_id=123&username=a%20b%3Ac&token=T-_&privacy=0&profile=99"
    "&packet_id=7&status=0&submit=1";
  ok1(end == end_expected);

  session.privacy = 2;
  const std::string private_end =
    TrackEndBody(app, session, 9, TrackEndStatus::HELP_SERIOUS_INJURY);
  const char *const private_end_expected =
    "action=track_end&app_key=KEY&app_version=7.47&device_id=xcsoar"
    "&session_id=123&username=a%20b%3Ac&token=T-_&privacy=2&profile=99"
    "&packet_id=9&status=4&submit=1";
  ok1(private_end == private_end_expected);

  /* '&' and '=' in a value must not split the parameter */
  const std::string tricky = LoginBody(app, "tok", "a&b=c");
  const char *const tricky_expected =
    "action=login&app_key=KEY&app_version=7.47&device_id=xcsoar"
    "&session_id=0&token=tok&username=a%26b%3Dc";
  ok1(tricky == tricky_expected);
}

static void
TestService()
{
  const auto &service = GetService();

  ok1(service.name == "Loctome");
  ok1(service.url == "https://ts.loctome.com/xcsoar");
  ok1(service.post);
  ok1(service.login == LoginBody);
  ok1(service.track == TrackBody);
  ok1(service.track_end == TrackEndBody);
}

int
main()
{
  plan_tests(3 + 10 + 7 + 6);

  TestToken();
  TestParseReply();
  TestBodies();
  TestService();

  return exit_status();
}
