// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "net/client/WeGlide/FlightData.hpp"
#include "TestUtil.hpp"

#include <boost/json.hpp>

/* The live reply shape (2026-12): no registration, no competition_id,
   no aircraft kind and no scoring class. */
static constexpr char kSparse[] =
  R"([{"id":1163617,)"
  R"("user":{"id":900,"name":"Philipp Wollschlegel"},)"
  R"("aircraft":{"id":291,"name":"G 103 Twin Astir RG"},)"
  R"("scoring_date":"2026-07-18",)"
  R"("takeoff_time":"2026-07-18T14:56:28+00:00"}])";

/* The shape the old interpreter required. */
static constexpr char kFull[] =
  R"([{"id":42,"scoring_date":"2026-12-07",)"
  R"("registration":"HB-1988","competition_id":"i8",)"
  R"("user":{"id":900,"name":"Philipp Wollschlegel"},)"
  R"("aircraft":{"id":472,"name":"LS 7","kind":"GA","sc_class":"Club"}}])";

/* Optional fields may also be present but null. */
static constexpr char kNull[] =
  R"([{"id":43,"scoring_date":"2026-12-07",)"
  R"("registration":null,"competition_id":null,)"
  R"("user":{"id":900,"name":null},)"
  R"("aircraft":{"id":472,"name":null,"kind":null,"sc_class":null}}])";

static void
TestParse()
{
  const auto sparse = WeGlide::ParseFlightData(boost::json::parse(kSparse));
  ok1(sparse.has_value());
  ok1(sparse->flight_id == 1163617);
  ok1(sparse->user.id == 900);
  ok1(sparse->user.name == "Philipp Wollschlegel");
  ok1(sparse->aircraft.id == 291);
  ok1(sparse->aircraft.name == "G 103 Twin Astir RG");
  ok1(sparse->scoring_date == "2026-07-18");
  ok1(sparse->registration.empty());
  ok1(sparse->competition_id.empty());
  ok1(sparse->aircraft.kind.empty());
  ok1(sparse->aircraft.sc_class.empty());

  const auto full = WeGlide::ParseFlightData(boost::json::parse(kFull));
  ok1(full.has_value());
  ok1(full->flight_id == 42);
  ok1(full->scoring_date == "2026-12-07");
  ok1(full->registration == "HB-1988");
  ok1(full->competition_id == "i8");
  ok1(full->user.id == 900);
  ok1(full->aircraft.id == 472);
  ok1(full->aircraft.name == "LS 7");
  ok1(full->aircraft.kind == "GA");
  ok1(full->aircraft.sc_class == "Club");

  const auto null_fields = WeGlide::ParseFlightData(boost::json::parse(kNull));
  ok1(null_fields.has_value());
  ok1(null_fields->flight_id == 43);
  ok1(null_fields->registration.empty());
  ok1(null_fields->competition_id.empty());
  ok1(null_fields->user.name.empty());
  ok1(null_fields->aircraft.name.empty());
  ok1(null_fields->aircraft.kind.empty());
  ok1(null_fields->aircraft.sc_class.empty());

  /* No flight id: the caller must treat the upload as failed. */
  ok1(!WeGlide::ParseFlightData(boost::json::parse(
        R"([{"user":{"id":900}}])")));
  ok1(!WeGlide::ParseFlightData(boost::json::parse(
        R"([{"id":"1163617"}])")));
  /* zero is not a flight id */
  ok1(!WeGlide::ParseFlightData(boost::json::parse(R"([{"id":0}])")));
  ok1(!WeGlide::ParseFlightData(boost::json::parse(R"([])")));
  ok1(!WeGlide::ParseFlightData(boost::json::parse(R"({"id":1})")));
  ok1(!WeGlide::ParseFlightData(boost::json::parse(R"(null)")));

  /* No user and no aircraft object at all: the nested strings must
     come out empty, not as indeterminate buffer contents. */
  const auto bare = WeGlide::ParseFlightData(boost::json::parse(
    R"([{"id":44}])"));
  ok1(bare.has_value());
  ok1(bare->flight_id == 44);
  ok1(bare->user.id == 0);
  ok1(bare->user.name.empty());
  ok1(bare->aircraft.id == 0);
  ok1(bare->aircraft.name.empty());
  ok1(bare->aircraft.kind.empty());
  ok1(bare->aircraft.sc_class.empty());
  ok1(bare->scoring_date.empty());
  ok1(bare->registration.empty());
  ok1(bare->competition_id.empty());
}

int
main()
{
  plan_tests(46);

  TestParse();

  return exit_status();
}
