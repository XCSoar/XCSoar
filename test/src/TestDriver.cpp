// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Device/Config.hpp"
#include "Device/Declaration.hpp"
#include "Device/Driver.hpp"
#include "Device/Driver/AirControlDisplay.hpp"
#include "Device/Driver/AirControlDisplay/Internal.hpp"
#include "Device/Driver/AltairPro.hpp"
#include "Device/Driver/BlueFlyVario.hpp"
#include "Device/Driver/BorgeltB50.hpp"
#include "Device/Driver/CAI302.hpp"
#include "Device/Driver/CAI302/Protocol.hpp"
#include "Device/Driver/CProbe.hpp"
#include "Device/Driver/Condor.hpp"
#include "Device/Driver/Condor3Spectate.hpp"
#include "Device/Driver/Condor3UDP.hpp"
#include "Device/Driver/EW.hpp"
#include "Device/Driver/EWMicroRecorder.hpp"
#include "Device/Driver/Eye.hpp"
#include "Device/Driver/FLARM.hpp"
#include "Device/Driver/FLARM/Device.hpp"
#include "Device/Driver/FLARM/RangeParser.hpp"
#include "Device/Error.hpp"
#include "Device/Driver/FlyNet.hpp"
#include "Device/Driver/FlymasterF1.hpp"
#include "Device/Driver/Flytec.hpp"
#include "Device/Driver/Generic.hpp"
#include "Device/Driver/ILEC.hpp"
#include "Device/Driver/IMI.hpp"
#include "Device/Driver/LX.hpp"
#include "Device/Driver/LX/Internal.hpp"
#include "Device/Driver/LX/LXNavDeclare.hpp"
#include "Device/Driver/LX/LXNAVVario.hpp"
#include "Device/Driver/LX/NanoFileTransfer.hpp"
#include "Device/Driver/LX/NanoLogger.hpp"
#include "Device/Driver/LX_EOS/LXEosDevice.hpp"
#include "Device/Driver/LX_Eos.hpp"
#include "Device/Driver/Larus.hpp"
#include "Device/Driver/Leonardo.hpp"
#include "Device/Driver/LevilAHRS_G.hpp"
#include "Device/Driver/LoEFGREN.hpp"
#include "Device/Driver/OpenVario.hpp"
#include "Device/Driver/PosiGraph.hpp"
#include "Device/Driver/Vaulter.hpp"
#include "Device/Driver/Vega.hpp"
#include "Device/Driver/Volkslogger.hpp"
#include "Device/Driver/Westerboer.hpp"
#include "Device/Driver/XCTracer.hpp"
#include "Device/Driver/XCVario.hpp"
#include "Device/Driver/Zander.hpp"
#include "Device/Parser.hpp"
#include "Device/Port/NullPort.hpp"
#include "NMEA/Checksum.hpp"
#include "DumpPort.hpp"
#include "Device/Driver/LX/LXNAVPolarConversion.hpp"
#include "Engine/GlideSolvers/GlidePolar.hpp"
#include "FLARM/Error.hpp"
#include "FLARM/Progress.hpp"
#include "FLARM/Range.hpp"
#include "FLARM/State.hpp"
#include "FLARM/Global.hpp"
#include "FLARM/TrafficDatabases.hpp"
#include "FLARM/MessagingRecord.hpp"
#include "Tracking/SkyLines/FlarmTrafficBuilder.hpp"
#include "Tracking/SkyLines/TrafficExtensions.hpp"
#include "Tracking/SkyLines/Protocol.hpp"
#include "Tracking/SkyLines/Handler.hpp"
#include "Tracking/CloudSettings.hpp"
#include "Device/RecordedFlight.hpp"
#include "Device/device.hpp"
#include "Engine/Waypoint/Waypoint.hpp"
#include "Engine/Waypoint/Ptr.hpp"
#include "FaultInjectionPort.hpp"
#include "Input/InputEvents.hpp"
#include "Logger/Settings.hpp"
#include "LocalPath.hpp"
#include "Geo/Gravity.hpp"
#include "NMEA/Checksum.hpp"
#include "NMEA/Derived.hpp"
#include "NMEA/GPSState.hpp"
#include "NMEA/Info.hpp"
#include "NMEA/InputLine.hpp"
#include "NMEA/MoreData.hpp"
#include "Operation/Operation.hpp"
#include "Plane/Plane.hpp"
#include "Protection.hpp"
#include "TestUtil.hpp"
#include "Units/System.hpp"
#include "io/FileOutputStream.hxx"
#include "io/NullDataHandler.hpp"
#include "system/FileUtil.hpp"
#include "system/Path.hpp"
#include "util/NumberParser.hpp"
#include "util/StringSplit.hxx"
#include "util/SpanCast.hxx"
#include "util/StaticString.hxx"
#include "util/ByteOrder.hxx"
#include "util/PackedFloat.hxx"

#include <fmt/format.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <future>
#include <memory>
#include <span>
#include <string>
#include <thread>

#ifdef _WIN32
#include <process.h>
/* winerror.h may define NO_ERROR after FLARM/Error.hpp was included. */
#undef NO_ERROR
#else
#include <unistd.h>
#endif

using std::string_view_literals::operator""sv;

static const DeviceConfig dummy_config = DeviceConfig();

static unsigned long
GetProcessId() noexcept
{
#ifdef _WIN32
  return (unsigned long)_getpid();
#else
  return (unsigned long)getpid();
#endif
}

static AllocatedPath
MakeTestDriverDataPath() noexcept
{
  using namespace std::chrono;

  const auto timestamp = duration_cast<microseconds>(
    system_clock::now().time_since_epoch()).count();

  StaticString<96> name;
  name.Format("TestDriverDataPath-%lld-%lu",
              (long long)timestamp,
              GetProcessId());
  return AllocatedPath::Build(Path("output"), name.c_str());
}

/*
 * Unit tests
 */

static void
TestGeneric()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);

  /* no GPS reception */
  ok1(parser.ParseLine("$GPRMC,082310.141,V,,,,,230610*25", nmea_info));
  ok1(nmea_info.alive);
  ok1(!nmea_info.location_available);
  ok1(nmea_info.date_time_utc.year == 2010);
  ok1(nmea_info.date_time_utc.month == 6);
  ok1(nmea_info.date_time_utc.day == 23);
  ok1(nmea_info.date_time_utc.hour == 8);
  ok1(nmea_info.date_time_utc.minute == 23);
  ok1(nmea_info.date_time_utc.second == 10);
  ok1(equals(nmea_info.time, TimeStamp{FloatDuration{8 * 3600 + 23 * 60 + 10.141}}));

  /* got a GPS fix */
  ok1(parser.ParseLine("$GPRMC,082311,A,5103.5403,N,00741.5742,E,055.3,022.4,230610,000.3,W*6C",
                                      nmea_info));
  ok1(nmea_info.alive);
  ok1(nmea_info.location_available);
  ok1(nmea_info.date_time_utc.hour == 8);
  ok1(nmea_info.date_time_utc.minute == 23);
  ok1(nmea_info.date_time_utc.second == 11);
  ok1(equals(nmea_info.location.longitude, 7.693));
  ok1(equals(nmea_info.location.latitude, 51.059));
  ok1(!nmea_info.baro_altitude_available);
  ok1(nmea_info.variation_available);
  ok1(equals(nmea_info.variation, -000.3));

  /* baro altitude (proprietary Garmin sentence) */
  ok1(parser.ParseLine("$PGRMZ,100,m,3*11", nmea_info));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 100));

  /* Magnetic Heading ok */
  ok1(parser.ParseLine("$HCHDM,182.7,M*25", nmea_info));
  ok1(nmea_info.attitude.heading_available);
  ok1(equals(nmea_info.attitude.heading, 182.7));

  /* Magnetic Heading bad char */
  ok1(!parser.ParseLine("$HCHDM,1x2.7,M*25", nmea_info));

  /* Magnetic Heading bad checksum */
  ok1(!parser.ParseLine("$HCHDM,182.7,M*26", nmea_info));

  /* Magnetic Heading, checksum in lower case */
  ok1(parser.ParseLine("$HCHDM,182.8,M*2a", nmea_info));
  ok1(equals(nmea_info.attitude.heading, 182.8));

  /* Magnetic Heading, right value but not two hex digits (#2127) */
  ok1(!parser.ParseLine("$HCHDM,182.8,M* 2A", nmea_info));
  ok1(!parser.ParseLine("$HCHDM,182.8,M*0x2A", nmea_info));

  ok1(parser.ParseLine("$WIMWV,12.1,T,10.1,M,A*24", nmea_info));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 12.1));
  ok1(nmea_info.external_wind.norm == 10.1);
}

static void
TestTasman()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(parser.ParseLine("$PTAS1,200,200,02426,000*25", nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 0));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, Units::ToSysUnit(426, Unit::FEET)));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 0));

  ok1(parser.ParseLine("$PTAS1,234,000,00426,062*26", nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, Units::ToSysUnit(3.4, Unit::KNOTS)));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, Units::ToSysUnit(-1574, Unit::FEET)));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, Units::ToSysUnit(62, Unit::KNOTS)));
}

static void
TestLK8EX1()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* pressure present: altitude field ignored; voltage battery */
  ok1(parser.ParseLine("$LK8EX1,101325,99999,0,25.0,3.70*31", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 101325));
  ok1(!nmea_info.pressure_altitude_available);
  ok1(nmea_info.noncomp_vario_available);
  ok1(equals(nmea_info.noncomp_vario, 0));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToCelsius(), 25));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 3.70));
  ok1(!nmea_info.battery_level_available);

  /* altitude-only + negative vario; missing temp/battery sentinels */
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(parser.ParseLine("$LK8EX1,999999,1500,-50,99,999*2A", nmea_info));
  ok1(!nmea_info.static_pressure_available);
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 1500));
  ok1(nmea_info.noncomp_vario_available);
  ok1(equals(nmea_info.noncomp_vario, -0.5));
  ok1(!nmea_info.temperature_available);
  ok1(!nmea_info.voltage_available);
  ok1(!nmea_info.battery_level_available);

  /* all missing sentinels */
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(parser.ParseLine("$LK8EX1,999999,99999,9999,99,999*3F", nmea_info));
  ok1(!nmea_info.static_pressure_available);
  ok1(!nmea_info.pressure_altitude_available);
  ok1(!nmea_info.noncomp_vario_available);
  ok1(!nmea_info.temperature_available);
  ok1(!nmea_info.voltage_available);
  ok1(!nmea_info.battery_level_available);

  /* battery percentage encoding (14%) */
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(parser.ParseLine("$LK8EX1,98725,99999,120,21.5,1014*18", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 98725));
  ok1(nmea_info.noncomp_vario_available);
  ok1(equals(nmea_info.noncomp_vario, 1.2));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToCelsius(), 21.5));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 14));
  ok1(!nmea_info.voltage_available);

  /* 0% battery via 1000+percent */
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(parser.ParseLine("$LK8EX1,101325,99999,0,25,1000*34", nmea_info));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 0));
  ok1(!nmea_info.voltage_available);

  /* bad checksum */
  ok1(!parser.ParseLine("$LK8EX1,101325,99999,0,25.0,3.70*00", nmea_info));
}

static void
TestFLARM()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(parser.ParseLine("$PFLAU,3,1,1,1,0*50",
                                      nmea_info));
  ok1(nmea_info.flarm.status.rx == 3);
  ok1(nmea_info.flarm.status.tx);
  ok1(nmea_info.flarm.status.gps == FlarmStatus::GPSStatus::GPS_2D);
  ok1(nmea_info.flarm.status.alarm_level == FlarmTraffic::AlarmType::NONE);
  ok1(nmea_info.flarm.traffic.GetActiveTrafficCount() == 0);
  ok1(!nmea_info.flarm.traffic.new_traffic);
  ok1(!nmea_info.flarm.status.has_extended);

  // PFLAU with all 10 fields: alarm=2, bearing=45, type=3, vert=-200,
  // dist=1500, ID=DDA85C
  ok1(parser.ParseLine("$PFLAU,5,1,2,1,2,45,3,-200,1500,DDA85C*5D",
                       nmea_info));
  ok1(nmea_info.flarm.status.rx == 5);
  ok1(nmea_info.flarm.status.alarm_level == FlarmTraffic::AlarmType::IMPORTANT);
  ok1(nmea_info.flarm.status.has_extended);
  ok1(nmea_info.flarm.status.has_bearing);
  ok1(nmea_info.flarm.status.relative_bearing == 45);
  ok1(nmea_info.flarm.status.alarm_type == 3);
  ok1(nmea_info.flarm.status.relative_vertical == -200);
  ok1(nmea_info.flarm.status.relative_distance == 1500);
  ok1(nmea_info.flarm.status.target_id == FlarmId::Parse("DDA85C", NULL));

  // PFLAU alarm=3 with negative bearing
  ok1(parser.ParseLine("$PFLAU,8,1,2,1,3,-30,2,150,800,DEADFF*63",
                       nmea_info));
  ok1(nmea_info.flarm.status.alarm_level == FlarmTraffic::AlarmType::URGENT);
  ok1(nmea_info.flarm.status.has_extended);
  ok1(nmea_info.flarm.status.relative_bearing == -30);
  ok1(nmea_info.flarm.status.alarm_type == 2);
  ok1(nmea_info.flarm.status.relative_vertical == 150);
  ok1(nmea_info.flarm.status.relative_distance == 800);
  ok1(nmea_info.flarm.status.target_id == FlarmId::Parse("DEADFF", NULL));

  // PFLAU Alert Zone alarm (FTD-012 spec example): AlarmType=0x41
  // (skydiver drop zone), hex-encoded per spec
  ok1(parser.ParseLine("$PFLAU,2,1,2,1,1,0,41,0,0,A25703*38",
                       nmea_info));
  ok1(nmea_info.flarm.status.alarm_level ==
      FlarmTraffic::AlarmType::LOW);
  ok1(nmea_info.flarm.status.has_extended);
  ok1(nmea_info.flarm.status.relative_bearing == 0);
  ok1(nmea_info.flarm.status.alarm_type == 0x41);
  ok1(nmea_info.flarm.status.relative_vertical == 0);
  ok1(nmea_info.flarm.status.relative_distance == 0);
  ok1(nmea_info.flarm.status.target_id == FlarmId::Parse("A25703", NULL));

  // PFLAU non-directional alarm (PCAS): no bearing, but the vertical
  // and the distance
  ok1(parser.ParseLine("$PFLAU,4,1,2,1,3,,2,-120,500,*62",
                       nmea_info));
  ok1(nmea_info.flarm.status.alarm_level == FlarmTraffic::AlarmType::URGENT);
  ok1(nmea_info.flarm.status.has_extended);
  ok1(!nmea_info.flarm.status.has_bearing);
  ok1(nmea_info.flarm.status.alarm_type == 2);
  ok1(nmea_info.flarm.status.has_vertical);
  ok1(nmea_info.flarm.status.relative_vertical == -120);
  ok1(nmea_info.flarm.status.relative_distance == 500);

  // PFLAU non-directional alarm with neither bearing nor vertical
  ok1(parser.ParseLine("$PFLAU,4,1,2,1,3,,2,,,*49",
                       nmea_info));
  ok1(nmea_info.flarm.status.alarm_level == FlarmTraffic::AlarmType::URGENT);
  ok1(nmea_info.flarm.status.alarm_type == 2);
  ok1(!nmea_info.flarm.status.has_bearing);
  ok1(!nmea_info.flarm.status.has_vertical);
  ok1(!nmea_info.flarm.status.has_extended);

  // PFLAU with empty bearing fields (no alarm target)
  ok1(parser.ParseLine("$PFLAU,3,1,2,1,0,,0,,*63",
                       nmea_info));
  ok1(nmea_info.flarm.status.alarm_level == FlarmTraffic::AlarmType::NONE);
  ok1(!nmea_info.flarm.status.has_extended);
  ok1(!nmea_info.flarm.status.has_bearing);

  ok1(parser.ParseLine("$PFLAA,0,100,-150,10,2,DDA85C,123,13,24,1.4,2*7f",
                                      nmea_info));
  ok1(nmea_info.flarm.traffic.new_traffic);
  ok1(nmea_info.flarm.traffic.GetActiveTrafficCount() == 1);

  FlarmId id = FlarmId::Parse("DDA85C", NULL);

  FlarmTraffic *traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->valid);
    ok1(traffic->alarm_level == FlarmTraffic::AlarmType::NONE);
    ok1(equals(traffic->relative_north, 100));
    ok1(equals(traffic->relative_east, -150));
    ok1(equals(traffic->relative_altitude, 10));
    ok1(equals(traffic->track, 123));
    ok1(traffic->track_received);
    ok1(equals(traffic->turn_rate, 13));
    ok1(traffic->turn_rate_received);
    ok1(equals(traffic->speed, 24));
    ok1(traffic->speed_received);
    ok1(equals(traffic->climb_rate, 1.4));
    ok1(traffic->climb_rate_received);
    ok1(traffic->type == FlarmTraffic::AircraftType::TOW_PLANE);
    ok1(!traffic->stealth);
    ok1(traffic->id_type == FlarmTraffic::IdType::FLARM);
    ok1(traffic->source == FlarmTraffic::SourceType::FLARM);
    ok1(!traffic->rssi_available);
    ok1(!traffic->no_track);
  } else {
    skip(19, 0, "traffic == NULL");
  }

  ok1(parser.ParseLine("$PFLAA,2,20,10,24,2,DEADFF,,,,,1*46",
                                      nmea_info));
  ok1(nmea_info.flarm.traffic.GetActiveTrafficCount() == 2);

  id = FlarmId::Parse("DEADFF", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->valid);
    ok1(traffic->alarm_level == FlarmTraffic::AlarmType::IMPORTANT);
    ok1(equals(traffic->relative_north, 20));
    ok1(equals(traffic->relative_east, 10));
    ok1(equals(traffic->relative_altitude, 24));
    ok1(!traffic->track_received);
    ok1(!traffic->turn_rate_received);
    ok1(!traffic->speed_received);
    ok1(!traffic->climb_rate_received);
    ok1(traffic->type == FlarmTraffic::AircraftType::GLIDER);
    ok1(traffic->stealth);
  } else {
    skip(12, 0, "traffic == NULL");
  }

  ok1(parser.ParseLine("$PFLAA,0,1206,574,21,2,DDAED5,196,,32,1.0,C*62",
                       nmea_info));
  ok1(nmea_info.flarm.traffic.GetActiveTrafficCount() == 3);

  id = FlarmId::Parse("DDAED5", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->valid);
    ok1(traffic->alarm_level == FlarmTraffic::AlarmType::NONE);
    ok1(equals(traffic->relative_north, 1206));
    ok1(equals(traffic->relative_east, 574));
    ok1(equals(traffic->relative_altitude, 21));
    ok1(equals(traffic->track, 196));
    ok1(traffic->track_received);
    ok1(!traffic->turn_rate_received);
    ok1(equals(traffic->speed, 32));
    ok1(traffic->speed_received);
    ok1(equals(traffic->climb_rate, 1.0));
    ok1(traffic->climb_rate_received);
    ok1(traffic->type == FlarmTraffic::AircraftType::AIRSHIP);
    ok1(!traffic->stealth);
  } else {
    skip(15, 0, "traffic == NULL");
  }

  /* ADS-B airliner GS via PFLAA; used to wrap RoughSpeed above 127 m/s. */
  ok1(parser.ParseLine("$PFLAA,0,100,-150,10,1,4CAAAA,90,,223,0,8*1B",
                       nmea_info));

  id = FlarmId::Parse("4CAAAA", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->speed_received);
    ok1(equals(traffic->speed, 223));
  } else {
    skip(2, 0, "traffic == NULL");
  }

  // PFLAA with IDType=0 (random ID)
  ok1(parser.ParseLine("$PFLAA,0,300,400,20,0,ABC123,90,,20,,8*30",
                       nmea_info));

  id = FlarmId::Parse("ABC123", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->id_type == FlarmTraffic::IdType::RANDOM);
  } else {
    skip(1, 0, "traffic == NULL");
  }

  // PFLAA with IDType=1 (ICAO address)
  ok1(parser.ParseLine("$PFLAA,0,300,400,20,1,4CA123,90,,20,,8*47",
                       nmea_info));

  id = FlarmId::Parse("4CA123", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->id_type == FlarmTraffic::IdType::ICAO);
  } else {
    skip(1, 0, "traffic == NULL");
  }

  // PFLAA with empty IDType (Mode-C, unknown)
  ok1(parser.ParseLine("$PFLAA,0,300,400,20,,MODEC1,90,,20,,8*01",
                       nmea_info));

  id = FlarmId::Parse("MODEC1", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->id_type == FlarmTraffic::IdType::UNKNOWN);
  } else {
    skip(1, 0, "traffic == NULL");
  }

  // PFLAA v8+ with NoTrack=0, Source=ADS-B (1), RSSI=-85
  ok1(parser.ParseLine("$PFLAA,0,200,-300,15,2,AABB01,180,5,30,0.8,1,0,1,-85*48",
                       nmea_info));

  id = FlarmId::Parse("AABB01", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->id_type == FlarmTraffic::IdType::FLARM);
    ok1(traffic->source == FlarmTraffic::SourceType::ADSB);
    ok1(traffic->source_received);
    ok1(traffic->rssi_available);
    ok1(traffic->rssi == -85);
    ok1(!traffic->no_track);
    ok1(traffic->type == FlarmTraffic::AircraftType::GLIDER);
    ok1(equals(traffic->track, 180));
  } else {
    skip(8, 0, "traffic == NULL");
  }

  // PFLAA v9+ with Source=Mode-S (6), NoTrack=0, no RSSI
  ok1(parser.ParseLine("$PFLAA,0,50,80,5,2,AABB02,90,,20,,8,0,6*7B",
                       nmea_info));

  id = FlarmId::Parse("AABB02", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->source == FlarmTraffic::SourceType::MODES);
    ok1(!traffic->rssi_available);
    ok1(!traffic->no_track);
    ok1(traffic->type == FlarmTraffic::AircraftType::POWERED_AIRCRAFT);
  } else {
    skip(4, 0, "traffic == NULL");
  }

  // PFLAA stealth with NoTrack=1 (no Source/RSSI)
  ok1(parser.ParseLine("$PFLAA,0,50,80,5,2,AABB03,,,,,1,1*63",
                       nmea_info));

  id = FlarmId::Parse("AABB03", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->source == FlarmTraffic::SourceType::FLARM);
    ok1(!traffic->source_received);
    ok1(traffic->stealth);
    ok1(traffic->no_track);
    ok1(!traffic->rssi_available);
  } else {
    skip(5, 0, "traffic == NULL");
  }

  // PFLAA v8+ with NoTrack=0, out-of-range source (9 -> defaults to FLARM)
  ok1(parser.ParseLine("$PFLAA,0,50,80,5,2,AABB04,90,,20,,8,0,9*72",
                       nmea_info));

  id = FlarmId::Parse("AABB04", NULL);
  traffic = nmea_info.flarm.traffic.FindTraffic(id);
  if (ok1(traffic != NULL)) {
    ok1(traffic->source == FlarmTraffic::SourceType::FLARM);
    ok1(!traffic->source_received);
  } else {
    skip(2, 0, "traffic == NULL");
  }

  // PFLAE without message (pre-v7 style)
  ok1(parser.ParseLine("$PFLAE,A,0,0*33", nmea_info));
  ok1(nmea_info.flarm.error.severity == FlarmError::Severity::NO_ERROR);
  ok1(nmea_info.flarm.error.code == (FlarmError::Code)0);
  ok1(nmea_info.flarm.error.message.empty());

  // PFLAE without message, severity > 0
  ok1(parser.ParseLine("$PFLAE,A,2,81*08", nmea_info));
  ok1(nmea_info.flarm.error.severity == FlarmError::REDUCED_FUNCTIONALITY);
  ok1(nmea_info.flarm.error.code == FlarmError::OBSTACLE_DATABASE);
  ok1(nmea_info.flarm.error.message.empty());

  // PFLAE with device message (v7+)
  ok1(parser.ParseLine("$PFLAE,A,3,11,Software expiry*2C", nmea_info));
  ok1(nmea_info.flarm.error.severity == FlarmError::FATAL_PROBLEM);
  ok1(nmea_info.flarm.error.code == FlarmError::FIRMWARE_TIMEOUT);
  ok1(nmea_info.flarm.error.message.equals("Software expiry"));

  // PFLAJ: in flight, recording, TIS-B unavailable
  ok1(parser.ParseLine("$PFLAJ,A,1,1,0*20", nmea_info));
  ok1(nmea_info.flarm.state.available);
  ok1(nmea_info.flarm.state.flight == FlarmState::Flight::IN_FLIGHT);
  ok1(nmea_info.flarm.state.recorder == FlarmState::Recorder::RECORDING);

  // PFLAJ: on ground, recorder off (no TIS-B field)
  ok1(parser.ParseLine("$PFLAJ,A,0,0*3C", nmea_info));
  ok1(nmea_info.flarm.state.flight == FlarmState::Flight::ON_GROUND);
  ok1(nmea_info.flarm.state.recorder == FlarmState::Recorder::OFF);

  // PFLAJ: in flight, baro-only recording
  ok1(parser.ParseLine("$PFLAJ,A,1,2*3F", nmea_info));
  ok1(nmea_info.flarm.state.flight == FlarmState::Flight::IN_FLIGHT);
  ok1(nmea_info.flarm.state.recorder == FlarmState::Recorder::BARO_ONLY);

  // PFLAQ: PowerFLARM with Info field
  ok1(parser.ParseLine("$PFLAQ,IGC,2A8GJ7K1.IGC,55*43", nmea_info));
  ok1(nmea_info.flarm.progress.available);
  ok1(nmea_info.flarm.progress.operation.equals("IGC"));
  ok1(nmea_info.flarm.progress.info.equals("2A8GJ7K1.IGC"));
  ok1(nmea_info.flarm.progress.progress == 55);

  // PFLAQ: PowerFLARM with empty Info field
  ok1(parser.ParseLine("$PFLAQ,OBST,,10*6D", nmea_info));
  ok1(nmea_info.flarm.progress.operation.equals("OBST"));
  ok1(nmea_info.flarm.progress.info.empty());
  ok1(nmea_info.flarm.progress.progress == 10);

  // PFLAQ: Classic FLARM (no Info field at all)
  ok1(parser.ParseLine("$PFLAQ,IGC,25*00", nmea_info));
  ok1(nmea_info.flarm.progress.operation.equals("IGC"));
  ok1(nmea_info.flarm.progress.info.empty());
  ok1(nmea_info.flarm.progress.progress == 25);

  // PFLAQ: firmware update complete
  ok1(parser.ParseLine("$PFLAQ,FW,,100*46", nmea_info));
  ok1(nmea_info.flarm.progress.operation.equals("FW"));
  ok1(nmea_info.flarm.progress.progress == 100);

  // Ensure a database instance exists before PFLAM messages are parsed
  if (traffic_databases == nullptr)
    traffic_databases = new TrafficDatabases();

  ok1(parser.ParseLine("$PFLAM,U,2,DDAED5,AREG,48422D534941*0B", 
                        nmea_info));
  ok1(parser.ParseLine("$PFLAM,U,2,DDAED5,ACALL,5A4D*2F", 
                        nmea_info));
  ok1(parser.ParseLine("$PFLAM,U,2,DDAED5,PNAME,4F7276696C6C6520577269676874*43", 
                        nmea_info));
  ok1(parser.ParseLine("$PFLAM,U,2,DDAED5,ATYPE,436573736E6120313732*44", 
                        nmea_info));
  ok1(parser.ParseLine("$PFLAM,U,2,DDAED5,VHF,118.455,121.500,,*17",
                        nmea_info));

  id = FlarmId::Parse("DDAED5", NULL);
  auto mr = traffic_databases->flarm_messages.FindRecordById(id);
  if (ok1(mr.has_value())) {
    ok1(StringIsEqual(mr->registration.c_str(), "HB-SIA"));
    ok1(StringIsEqual(mr->callsign.c_str(), "ZM"));
    ok1(StringIsEqual(mr->pilot.c_str(), "Orville Wright"));
    ok1(StringIsEqual(mr->plane_type.c_str(), "Cessna 172"));
    ok1(mr->frequency.IsDefined());
    ok1(mr->frequency.GetKiloHertz() == 118455);
  } else {
    skip(6, 0, "messaging record missing");
  }

  // Clean up to avoid side effects across tests
  delete traffic_databases;
  traffic_databases = nullptr;
}

/**
 * $PFLAN,A,RANGE sentences (radio range statistics, FTD-012 ICD 7.22
 * chapter 8.18): empty fields are "not computed", not zero, and the
 * number of sectors is not fixed.
 */
static void
TestFlarmMinimumRange()
{
  /* FTD-041: 2 nm ahead, 1 nm to the sides and behind */
  ok1(equals(FlarmMinimumRange(Angle::Zero()), 3704));
  ok1(equals(FlarmMinimumRange(Angle::Degrees(90)), 1852));
  ok1(equals(FlarmMinimumRange(Angle::Degrees(180)), 1852));
  ok1(equals(FlarmMinimumRange(Angle::Degrees(270)), 1852));

  /* in between, more than to the side, less than ahead */
  const double half = FlarmMinimumRange(Angle::Degrees(45));
  ok1(half > 1852 && half < 3704);
  ok1(equals(FlarmMinimumRange(Angle::Degrees(-45)), half));
}

static void
TestFLARMRangeParser()
{
  FlarmRange range;

  ParsePFLANRange("RFTOP,A,5600,4800,,3600,", range);
  const auto &mean_a = range.channels[0].mean;
  ok1(mean_a.size() == 5);
  ok1(mean_a[0] == 5600u);
  ok1(mean_a[1] == 4800u);
  ok1(!mean_a[2].has_value());
  ok1(mean_a[3] == 3600u);
  ok1(!mean_a[4].has_value());
  ok1(range.channels[1].mean.empty());

  ParsePFLANRange("RFCNT,B,54,x,121", range);
  const auto &count_b = range.channels[1].count;
  ok1(count_b.size() == 3);
  ok1(count_b[0] == 54u);
  ok1(!count_b[1].has_value());
  ok1(count_b[2] == 121u);

  std::string deviation = "RFDEV,A";
  for (unsigned i = 0; i < 24; ++i)
    deviation += fmt::format(",{}", 100 + i);
  ParsePFLANRange(deviation, range);
  ok1(range.channels[0].deviation.size() == 24);
  ok1(range.channels[0].deviation[23] == 123u);

  ParsePFLANRange("STATS,5000", range);
  ok1(range.points == 5000u);

  ParsePFLANRange("TIMESPAN,1562000000,1563000000", range);
  ok1(range.first &&
      range.first->time_since_epoch() == std::chrono::seconds{1562000000});
  ok1(range.last &&
      range.last->time_since_epoch() == std::chrono::seconds{1563000000});

  /* the ICD may add statistic types; unknown ones change nothing */
  ParsePFLANRange("RFNEW,A,1,2,3", range);
  ParsePFLANRange("RFTOP,C,1,2,3", range);
  ok1(range.channels[0].mean.size() == 5);
}

/**
 * A #DumpPort that also answers: Read() hands out a prepared reply,
 * and a read past its end times out like a silent device.
 */
class ReplyPort : public DumpPort {
protected:
  std::string reply;

public:
  explicit ReplyPort(std::string_view _reply) noexcept
    :reply(_reply) {}

  std::size_t Read(std::span<std::byte> dest) override {
    const std::size_t n = std::min(dest.size(), reply.size());
    std::memcpy(dest.data(), reply.data(), n);
    reply.erase(0, n);
    return n;
  }

  void WaitRead(std::chrono::steady_clock::duration) override {
    if (reply.empty())
      throw DeviceTimeout{"no more data"};
  }
};

static std::string
MakeSentence(std::string_view body)
{
  return fmt::format("${}*{:02X}\r\n", body, NMEAChecksum(body));
}

class DeclarationReplyPort final : public ReplyPort {
public:
  DeclarationReplyPort() : ReplyPort("") {}

  std::size_t Write(std::span<const std::byte> src) override {
    const auto before = GetLines().size();
    const auto written = DumpPort::Write(src);
    if (GetLines().size() == before)
      return written;

    const std::string_view line = GetLines().back();
    if (line.starts_with("$PFLAC,S,")) {
      std::string body{line.substr(1, line.find('*') - 1)};
      body[6] = 'A';
      reply += MakeSentence(body);
    } else if (line.starts_with("$PDVSC,S,")) {
      const auto property = line.substr(9, line.find(',', 9) - 9);
      reply += MakeSentence(fmt::format("PDVSC,A,{},2026-01-01", property));
    }
    return written;
  }
};

static void
TestDeviceCoordinates()
{
  const struct {
    GeoPoint location;
    const char *altair_property;
    const char *flarm;
    const char *altair;
    const char *cai302;
    const char *lx_lat;
    const char *lx_lon;
    const char *lx_target;
  } cases[] = {
    {{Angle::Degrees(10.062623), Angle::Degrees(47.123461)}, "DeclStart",
     "4707408N,01003757E", "4707408N01003757E", "4707.4077N,01003.7574E",
     "4707.408N", "01003.757E", "4707.41,N,01003.76,E"},
    {{Angle::Degrees(-10.062623), Angle::Degrees(-47.123461)},
     "DeclTurnPoint1",
     "4707408S,01003757W", "4707408S01003757W", "4707.4077S,01003.7574W",
     "4707.408S", "01003.757W", "4707.41,S,01003.76,W"},
    {{Angle::Degrees(10.9999999), Angle::Degrees(47.9999999)},
     "DeclTurnPoint2",
     "4800000N,01100000E", "4800000N01100000E", "4800.0000N,01100.0000E",
     "4800.000N", "01100.000E", "4800.00,N,01100.00,E"},
    {{Angle::Degrees(-10.9999999), Angle::Degrees(-47.9999999)},
     "DeclFinish",
     "4800000S,01100000W", "4800000S01100000W", "4800.0000S,01100.0000W",
     "4800.000S", "01100.000W", "4800.00,S,01100.00,W"},
  };

  LoggerSettings logger_settings{};
  Plane plane{};
  Declaration declaration(logger_settings, plane, nullptr);
  for (const auto &test : cases) {
    Waypoint wp(test.location);
    wp.name = wp.shortname = "WP";
    declaration.Append(wp);
  }

  NullOperationEnvironment env;
  DeclarationReplyPort flarm_port, altair_port;
  std::unique_ptr<Device> flarm{flarm_driver.CreateOnPort(dummy_config,
                                                       flarm_port)};
  std::unique_ptr<Device> altair{altair_pro_driver.CreateOnPort(dummy_config,
                                                             altair_port)};
  ok1(flarm->Declare(declaration, nullptr, env));
  ok1(altair->Declare(declaration, nullptr, env));

  for (const auto &test : cases) {
    const auto flarm_command = fmt::format("$PFLAC,S,ADDWP,{},WP*",
                                           test.flarm);
    ok1(flarm_port.FindContaining(flarm_command) != nullptr);
    const auto altair_command = fmt::format("$PDVSC,S,{},{}WP*",
                                           test.altair_property, test.altair);
    ok1(altair_port.FindContaining(altair_command) != nullptr);

    ReplyPort cai302_port{"dn>"};
    CAI302::DeclareTP(cai302_port, 0, test.location, 123, "WP", env);
    cai302_port.Port::Write('\n'); // Complete the CR-terminated command.
    ok1(cai302_port.FindContaining(fmt::format("D,128,{},WP,123",
                                               test.cai302)) != nullptr);

    ok1(LXNavDeclare::FormatLat(test.location) == test.lx_lat);
    ok1(LXNavDeclare::FormatLon(test.location) == test.lx_lon);

    DumpPort lx_port;
    LXNAVVario::SetTarget(lx_port, env, "WP", test.location, 123);
    ok1(lx_port.FindContaining(fmt::format("$PLXVTARG,WP,{},123.0*",
                                            test.lx_target)) != nullptr);
  }
}

static void
TestFLARMRangeRequest()
{
  NullOperationEnvironment env;
  FlarmRange range;

  /* a complete answer, with a traffic sentence in between */
  {
    ReplyPort port{MakeSentence("PFLAU,0,1,1,1,0,,0,,") +
                   MakeSentence("PFLAN,A,RANGE,RFTOP,A,5600,,4800") +
                   MakeSentence("PFLAN,A,RANGE,STATS,5000") +
                   MakeSentence("PFLAN,A,RANGE")};
    std::unique_ptr<Device> device{flarm_driver.CreateOnPort(dummy_config,
                                                             port)};
    auto &flarm = static_cast<FlarmDevice &>(*device);
    ok1(flarm.ReadRangeStatistics(range, env));
    ok1(port.FindContaining("PFLAN,R,RANGE") != nullptr);
    ok1(range.channels[0].mean.size() == 3 &&
        !range.channels[0].mean[1].has_value() &&
        range.channels[0].mean[2] == 4800u);
    ok1(range.points == 5000u);
  }

  /* no terminating "$PFLAN,A,RANGE": incomplete */
  {
    ReplyPort port{MakeSentence("PFLAN,A,RANGE,STATS,5000")};
    std::unique_ptr<Device> device{flarm_driver.CreateOnPort(dummy_config,
                                                             port)};
    auto &flarm = static_cast<FlarmDevice &>(*device);
    ok1(!flarm.ReadRangeStatistics(range, env));
  }

  /* a Classic FLARM does not answer */
  {
    ReplyPort port{""};
    std::unique_ptr<Device> device{flarm_driver.CreateOnPort(dummy_config,
                                                             port)};
    auto &flarm = static_cast<FlarmDevice &>(*device);
    ok1(!flarm.ReadRangeStatistics(range, env));
  }

  {
    ReplyPort port{MakeSentence("PFLAN,A,RESET")};
    std::unique_ptr<Device> device{flarm_driver.CreateOnPort(dummy_config,
                                                             port)};
    auto &flarm = static_cast<FlarmDevice &>(*device);
    ok1(flarm.ResetRangeStatistics(env));
    ok1(port.FindContaining("PFLAN,S,RESET") != nullptr);
  }
}

/**
 * Run a simulation scenario on a FLARM that answers with #reply.
 *
 * @return the error message, or an empty string if the scenario
 * started
 */
static std::string
RunFLARMSimulation(std::string_view reply)
{
  NullOperationEnvironment env;
  ReplyPort port{reply};
  std::unique_ptr<Device> device{flarm_driver.CreateOnPort(dummy_config,
                                                           port)};
  auto &flarm = static_cast<FlarmDevice &>(*device);
  try {
    flarm.RunSimulation(2, env);
  } catch (const std::runtime_error &e) {
    return e.what();
  }

  ok1(port.FindContaining("PFLAF,S,2") != nullptr);
  return {};
}

static void
TestFLARMSimulation()
{
  /* started, with a traffic sentence in between */
  ok1(RunFLARMSimulation(MakeSentence("PFLAU,0,1,1,1,0,,0,,") +
                         MakeSentence("PFLAF,A,2")).empty());

  /* refused: the error type reaches the message */
  const std::string refused =
    RunFLARMSimulation(MakeSentence("PFLAF,A,ERROR,COMMAND"));
  ok1(refused.find("COMMAND") != std::string::npos);

  /* no answer: the driver's own message, not the port's timeout */
  ok1(RunFLARMSimulation("") ==
      "FLARM did not answer the simulation request");
}

/**
 * What the FLARM tells about itself on connect, which the XCSoar
 * Cloud needs to forward fixes to OGN (#1282).
 */
static void
TestFLARMOGNConfig()
{
  NullPort null;
  std::unique_ptr<Device> device{flarm_driver.CreateOnPort(dummy_config,
                                                           null)};

  NMEAInfo info;
  info.Reset();
  info.clock = TimeStamp{FloatDuration{1}};

  /* one sentence as the port thread passes it, without CR LF */
  const auto Line = [](std::string_view sentence) {
    return fmt::format("${}*{:02X}", sentence, NMEAChecksum(sentence));
  };

  const auto &hardware = info.flarm.hardware;
  ok1(hardware.radio_id_type == 0);
  ok1(!hardware.privacy_known);
  ok1(!hardware.no_tracking_known);

  ok1(device->ParseNMEA(Line("PFLAC,A,RADIOID,2,DD1234").c_str(),
                        info));
  ok1(hardware.radio_id == FlarmId::Parse("DD1234", nullptr));
  ok1(hardware.radio_id_type == 2);

  ok1(device->ParseNMEA(Line("PFLAC,A,RADIOID,1,3E4F21").c_str(),
                        info));
  ok1(hardware.radio_id_type == 1);

  /* an unknown type is not passed on */
  ok1(device->ParseNMEA(Line("PFLAC,A,RADIOID,7,3E4F21").c_str(),
                        info));
  ok1(hardware.radio_id_type == 0);

  ok1(device->ParseNMEA(Line("PFLAC,A,ACFT,1").c_str(), info));
  ok1(hardware.aircraft_type == 1);

  ok1(device->ParseNMEA(Line("PFLAC,A,PRIV,0").c_str(), info));
  ok1(hardware.privacy_known && !hardware.privacy);
  ok1(device->ParseNMEA(Line("PFLAC,A,NOTRACK,1").c_str(), info));
  ok1(hardware.no_tracking_known && hardware.no_tracking);

  /* an error answer changes nothing */
  ok1(device->ParseNMEA(Line("PFLAC,A,ERROR").c_str(), info));
  ok1(hardware.no_tracking_known && hardware.no_tracking);
}

/**
 * The FLARM falls silent and does not answer the request sent then;
 * the driver asks again once it talks (#1282).
 */
static void
TestFLARMOGNConfigRetry()
{
  NullOperationEnvironment env;
  ReplyPort port{""};
  std::unique_ptr<Device> device{flarm_driver.CreateOnPort(dummy_config,
                                                           port)};

  NMEAInfo info;
  info.Reset();
  info.clock = TimeStamp{FloatDuration{1}};

  const auto Answer = [&](std::string_view sentence) {
    const auto line = fmt::format("${}*{:02X}", sentence,
                                  NMEAChecksum(sentence));
    device->ParseNMEA(line.c_str(), info);
  };

  const auto CountRequests = [&port] {
    unsigned n = 0;
    for (const auto &line : port.GetLines())
      if (line.find("PFLAC,R,PRIV") != std::string::npos)
        ++n;
    return n;
  };

  const auto Tick = [&device](unsigned n) {
    for (unsigned i = 0; i < n; ++i)
      device->OnSysTicker();
  };

  device->EnableNMEA(env);
  ok1(CountRequests() == 1);

  /* only the radio id arrives: ask again after 30 ticks */
  Answer("PFLAC,A,RADIOID,1,7C6AAF");
  port.Clear();
  Tick(29);
  ok1(CountRequests() == 0);
  Tick(1);
  ok1(CountRequests() == 1);

  /* all answered: no more requests */
  Answer("PFLAC,A,ACFT,1");
  Answer("PFLAC,A,PRIV,0");
  Answer("PFLAC,A,NOTRACK,0");
  port.Clear();
  Tick(60);
  ok1(CountRequests() == 0);

  /* the link times out: nothing is sent until NMEA is enabled again,
     then the answers are needed again */
  device->LinkTimeout();
  Tick(60);
  ok1(CountRequests() == 0);
  device->EnableNMEA(env);
  port.Clear();
  Tick(30);
  ok1(CountRequests() == 1);

  /* a FLARM that never answers is asked at most 10 times */
  Tick(30 * 20);
  ok1(CountRequests() == 10);
}

static std::string
EncodeBase64(std::string_view src)
{
  static constexpr char digits[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

  std::string out;
  for (std::size_t i = 0; i < src.size(); i += 3) {
    const std::size_t n = std::min<std::size_t>(3, src.size() - i);
    uint32_t v = 0;
    for (std::size_t j = 0; j < 3; ++j)
      v = (v << 8) | (j < n ? uint8_t(src[i + j]) : 0);

    for (std::size_t j = 0; j < 4; ++j)
      out += j <= n ? digits[(v >> (18 - 6 * j)) & 0x3f] : '=';
  }
  return out;
}

/**
 * A LXNAV logger behind a #DumpPort: it answers the file transfer
 * (FILE_INFO, FILE_OK, FILE_DATA_LOST) and the row download (FLIGHT)
 * from a flight in memory, with the faults seen on real loggers.
 */
class NanoLoggerPort final : public DumpPort {
public:
  enum class Mode {
    /** no faults */
    CLEAN,

    /** a damaged, a dropped and a spliced block; FILE_DATA_LOST
        sends the rest of the window again */
    DAMAGE,

    /** ignores FILE_INFO, so only the rows work */
    NO_FILE,

    /** as #DAMAGE, but ignores FILE_DATA_LOST, as an S10 (firmware
        9.41) does */
    S_VARIO,

    /** as #DAMAGE, but answers FILE_DATA_LOST as a Nano 3 (firmware
        3.02) does: the lost block with Lost=1 and an unsigned
        checksum, then the rest of the window with the right
        checksums and a wrong payload; ignores a FILE_OK that does
        not end the current window */
    NANO_302,

    /** as #NANO_302, but its first answer to FILE_DATA_LOST does not
        arrive, as on a Bluetooth link that drops bytes */
    NANO_302_LOSSY,
  };

private:
  const std::string flight;
  const Mode mode;
  const bool ble;

  std::string reply;
  std::size_t handled_lines = 0;

  unsigned window = 0, window_start = 0;
  std::vector<std::string> blocks;
  std::vector<int32_t> chain;
  bool corrupted = false, dropped = false, spliced = false;
  bool resend_dropped = false, row_spliced = false;

public:
  NanoLoggerPort(std::string_view _flight, Mode _mode,
                 bool _ble = false) noexcept
    :flight(_flight), mode(_mode), ble(_ble) {}

  bool IsBleSerial() const noexcept override {
    return ble;
  }

  std::size_t Write(std::span<const std::byte> src) override {
    const std::size_t result = DumpPort::Write(src);
    while (handled_lines < GetLines().size())
      Handle(GetLines()[handled_lines++]);
    return result;
  }

  std::size_t Read(std::span<std::byte> dest) override {
    const std::size_t n = std::min(dest.size(), reply.size());
    std::memcpy(dest.data(), reply.data(), n);
    reply.erase(0, n);
    return n;
  }

  void WaitRead(std::chrono::steady_clock::duration) override {
    if (reply.empty())
      throw DeviceTimeout{"no more data"};
  }

private:
  bool IsNano302() const noexcept {
    return mode == Mode::NANO_302 || mode == Mode::NANO_302_LOSSY;
  }

  bool Damages() const noexcept {
    return mode != Mode::CLEAN && mode != Mode::NO_FILE;
  }

  std::string Block(unsigned n, char lost = '0',
                    bool unsigned_crc = false) const {
    const auto crc = unsigned_crc
      ? fmt::format("{}", uint32_t(chain[n]))
      : fmt::format("{}", chain[n]);
    return MakeSentence(fmt::format("PLXVC,FILE_DATA,A,{},{},{},{}",
                                    lost, n, crc, EncodeBase64(blocks[n])));
  }

  void SendWindow(unsigned start) {
    window_start = start;
    const unsigned end = std::min<unsigned>(start + window, blocks.size());
    for (unsigned n = start; n < end; ++n) {
      std::string s = Block(n);
      if (Damages() && n == 5 && !corrupted) {
        /* other data, valid NMEA checksum */
        corrupted = true;
        std::string body = s.substr(1, s.rfind('*') - 1);
        char &c = body[body.rfind(',') + 5];
        c = c == 'A' ? 'B' : 'A';
        s = MakeSentence(body);
      } else if (Damages() && n == 25 && !dropped) {
        dropped = true;
        continue;
      } else if (Damages() && n == 45 && !spliced) {
        /* lose the tail of 45 and the head of 46, as a Bluetooth
           buffer overrun does */
        spliced = true;
        const std::string next = Block(n + 1);
        s = s.substr(0, s.size() / 2) + next.substr(next.size() / 2);
        ++n;
      }

      reply += s;
    }
  }

  void Handle(const std::string &line) {
    if (line.starts_with("$PLXVC,FILE_INFO,R,")) {
      if (mode == Mode::NO_FILE)
        return;

      /* "$PLXVC,FILE_INFO,R,/<file>,<window>,<payload>*CS" */
      NMEAInputLine in(line.c_str() + 19);
      in.Skip();
      unsigned payload;
      if (!in.ReadChecked(window) || !in.ReadChecked(payload))
        return;

      blocks.clear();
      chain.clear();
      Nano::FileTransferCrc crc;
      for (std::size_t i = 0; i < flight.size(); i += payload) {
        blocks.emplace_back(flight.substr(i, payload));
        crc.Update(EncodeBase64(blocks.back()));
        chain.push_back(crc.Get());
      }

      SendWindow(0);
    } else if (line.starts_with("$PLXVC,FILE_OK,R,")) {
      const unsigned n = ParseUnsigned(line.c_str() + 17);
      if (n >= blocks.size()) {
        Nano::FileTransferCrc crc;
        crc.Update(std::string_view{flight});
        reply += MakeSentence(fmt::format("PLXVC,FILE_CRC32,A,{}",
                                          crc.Get()));
      } else if (!IsNano302() || n == window_start + window)
        SendWindow(n);
    } else if (line.starts_with("$PLXVC,FILE_DATA_LOST,R,")) {
      if (mode == Mode::S_VARIO)
        return;

      if (mode == Mode::NANO_302_LOSSY && !resend_dropped) {
        resend_dropped = true;
        return;
      }

      const unsigned n = ParseUnsigned(line.c_str() + 24);
      const unsigned end = std::min<unsigned>(window_start + window,
                                              blocks.size());
      if (IsNano302()) {
        reply += Block(n, '1', true);
        for (unsigned i = n + 1; i < end; ++i) {
          const std::string junk(blocks[i].size(), '\xe0');
          reply += MakeSentence(fmt::format("PLXVC,FILE_DATA,A,0,{},{},{}",
                                            i, uint32_t(chain[i]),
                                            EncodeBase64(junk)));
        }
      } else
        for (unsigned i = n; i < end; ++i)
          reply += Block(i);
    } else if (line.starts_with("$PLXVC,FLIGHT,R,")) {
      /* "$PLXVC,FLIGHT,R,<file>,<start>,<end>,*CS" */
      NMEAInputLine in(line.c_str() + 16);
      in.Skip();
      unsigned start, end;
      if (!in.ReadChecked(start) || !in.ReadChecked(end))
        return;

      std::vector<std::string_view> rows;
      for (std::string_view rest = flight; !rest.empty();) {
        auto [row, tail] = Split(rest, '\n');
        if (row.ends_with('\r'))
          row.remove_suffix(1);
        rows.push_back(row);
        rest = tail;
      }

      for (unsigned r = start; r < end && r <= rows.size(); ++r) {
        std::string_view row = rows[r - 1];
        if (Damages() && r == 10 && !row_spliced) {
          /* lose a character, with a valid NMEA checksum, as a splice
             does */
          row_spliced = true;
          row.remove_suffix(1);
        }

        reply += MakeSentence(fmt::format("PLXVC,FLIGHT,A,,{},{},{}",
                                          r, rows.size(), row));
      }
    }
  }
};

/**
 * The first row request is one line.  Every later request is at most
 * @p chunk lines, and at least one request uses the full chunk.
 */
static bool
FlightRowChunk(const NanoLoggerPort &port, unsigned chunk) noexcept
{
  bool first = true, saw_chunk = false;
  for (const auto &line : port.GetLines()) {
    if (!line.starts_with("$PLXVC,FLIGHT,R,"))
      continue;

    NMEAInputLine in(line.c_str() + 16);
    in.Skip();
    unsigned start, end;
    if (!in.ReadChecked(start) || !in.ReadChecked(end) || end <= start)
      return false;

    const unsigned n = end - start;
    if (first) {
      if (n != 1)
        return false;
      first = false;
    } else if (n > chunk)
      return false;
    else if (n == chunk)
      saw_chunk = true;
  }

  return saw_chunk;
}

static void
TestNanoDownloadFlight()
{
  /* about 80 blocks of 140 bytes, so the faults fall into different
     windows */
  std::string flight;
  for (unsigned i = 1; i <= 250; ++i)
    flight += fmt::format("LXXXROW{:04}abcdefghijklmnopqrstuvwxyz\r\n", i);

  RecordedFlightInfo info{};
  strcpy(info.internal.lx.nano_filename, "TEST0001.igc");
  info.internal.lx.nano_file_size = flight.size();

  const auto path = AllocatedPath::Build(GetPrimaryDataPath(),
                                         "nano-download.igc");

  using Mode = NanoLoggerPort::Mode;
  /* BLE uses the block transfer.  A logger that ignores FILE_INFO
     falls back to 7-line row requests. */
  for (const Mode mode : {Mode::CLEAN, Mode::DAMAGE, Mode::NO_FILE,
                          Mode::S_VARIO, Mode::NANO_302,
                          Mode::NANO_302_LOSSY}) {
    NanoLoggerPort port{flight, mode, true};
    NullOperationEnvironment env;
    File::Delete(path);

    const unsigned window = mode == Mode::S_VARIO ? 2 : 20;
    ok1(Nano::DownloadFlight(port, info, path, window, env));

    std::vector<char> result(flight.size() + 2);
    ok1(File::ReadString(path, result.data(), result.size()) &&
        flight == result.data());

    if (mode == Mode::NO_FILE) {
      ok1(port.FindContaining("PLXVC,FLIGHT,R,") != nullptr);
      ok1(FlightRowChunk(port, 7));
    } else
      ok1(port.FindContaining("PLXVC,FILE_CRC_OK,R") != nullptr &&
          port.FindContaining("PLXVC,FLIGHT,R,") == nullptr);
  }

  /* Classic serial and classic Bluetooth stay on the rows, 50 lines
     after the first, even when the logger can do the block transfer. */
  {
    NanoLoggerPort port{flight, Mode::CLEAN};
    NullOperationEnvironment env;
    File::Delete(path);

    ok1(Nano::DownloadFlight(port, info, path, 20, env));

    std::vector<char> result(flight.size() + 2);
    ok1(File::ReadString(path, result.data(), result.size()) &&
        flight == result.data());
    ok1(FlightRowChunk(port, 50));
    ok1(port.FindContaining("PLXVC,FILE_INFO,R,") == nullptr);
  }

  File::Delete(path);
}

/**
 * The rows of a real IGC file must fit their I and J records.  A row
 * that does not is asked for again; one that comes back the same is
 * kept, since the logger stored it like that.
 */
static void
TestNanoDownloadFlightRecordLength()
{
  std::string flight = "AXXXTEST\r\nHFDTE170825\r\n"
    "I013638FXA\r\nJ010810WDI\r\n";
  for (unsigned i = 1; i <= 60; ++i) {
    flight += fmt::format("B{:06}4902419N01124877EA0095601102{:03}\r\n",
                          124400 + i, i);
    if (i % 20 == 0)
      flight += fmt::format("K{:06}214\r\n", 124400 + i);
  }

  /* an LXNAV S10 wrote this K record with a 4-digit wind direction */
  flight += "K124419-214\r\n";
  flight += "GABCDEF\r\n";

  RecordedFlightInfo info{};
  strcpy(info.internal.lx.nano_filename, "TEST0002.igc");
  info.internal.lx.nano_file_size = flight.size();

  const auto path = AllocatedPath::Build(GetPrimaryDataPath(),
                                         "nano-download.igc");

  /* row 10 arrives spliced once */
  NanoLoggerPort port{flight, NanoLoggerPort::Mode::DAMAGE};
  NullOperationEnvironment env;
  File::Delete(path);

  ok1(Nano::DownloadFlight(port, info, path, 20, env));

  std::vector<char> result(flight.size() + 2);
  ok1(File::ReadString(path, result.data(), result.size()) &&
      flight == result.data());

  File::Delete(path);
}

static void
TestAltairRU()
{
  NullPort null;
  std::unique_ptr<Device> device{altair_pro_driver.CreateOnPort(dummy_config, null)};
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PTFRS,1,0,0,0,0,0,0,0,5,1,10,0,3,1338313437,0,0,0,,,2*4E",
                        nmea_info));

  ok1(nmea_info.engine_noise_level_available);
  ok1(nmea_info.engine_noise_level == 5);
  ok1(!nmea_info.voltage_available);

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PTFRS,1,0,0,0,0,0,0,0,342,1,10,0,3,1338313438,0,0,12743,,,2*42",
                        nmea_info));

  ok1(nmea_info.engine_noise_level_available);
  ok1(nmea_info.engine_noise_level == 342);
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 12.743));
}

static void
TestBlueFly()
{
  NullPort null;
  Device *device = bluefly_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  // repeat input to get stable filter output
  ok1(device->ParseNMEA("PRS 00017CBA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CBA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CBA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CBA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CBA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CBA", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 97466));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("PRS 00017CCA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CCA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CCA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CCA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CCA", nmea_info));
  ok1(device->ParseNMEA("PRS 00017CCA", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 97482));

  ok1(device->ParseNMEA("BAT 1068", nmea_info)); //4.2V
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 100.0));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 4.2));
  ok1(device->ParseNMEA("BAT EFE", nmea_info)); //3.84V
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 50.0));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 3.838));
  ok1(device->ParseNMEA("BAT ED8", nmea_info)); //3.80V
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 37.3333));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 3.8));

  ok1(device->ParseNMEA("TMP 231", nmea_info)); //23.1 °C
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToCelsius(), 23.1));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(!device->ParseNMEA("$BFV,101325,123,23.1,85,0*00", nmea_info));

  ok1(device->ParseNMEA("$BFV,101325,123,23.1,85,0*69", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 101325));
  ok1(nmea_info.noncomp_vario_available);
  ok1(equals(nmea_info.noncomp_vario, 1.23));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToCelsius(), 23.1));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 85.0));
  ok1(!nmea_info.dyn_pressure_available);
  ok1(!nmea_info.voltage_available);

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$BFX,101325,-50,18.5,40,12,3.84*74", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 101325));
  ok1(nmea_info.noncomp_vario_available);
  ok1(equals(nmea_info.noncomp_vario, -0.5));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToCelsius(), 18.5));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 40.0));
  ok1(nmea_info.dyn_pressure_available);
  ok1(equals(nmea_info.dyn_pressure.GetPascal(), 12));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 3.84));

  delete device;
}

static void
TestBorgeltB50()
{
  NullPort null;
  Device *device = b50_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PBB50,042,-01.1,1.0,12345,10,1.3,1,-28*75", nmea_info));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 21.60666666666667));
  ok1(equals(nmea_info.indicated_airspeed, 57.15892189196558));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -0.5658888888888889));
  ok1(nmea_info.settings.mac_cready_available);
  ok1(equals(nmea_info.settings.mac_cready, 0.5144444444444444));
  ok1(nmea_info.settings.bugs_available);
  ok1(equals(nmea_info.settings.bugs, 0.9));
  ok1(nmea_info.settings.ballast_overload_available);
  ok1(equals(nmea_info.settings.ballast_overload, 1.3));
  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::CIRCLING);
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(), 245.15));

  /* 0 is cruise: the Borgelt documentation has the switch the other
     way round, the devices send it like this (#812) */
  ok1(device->ParseNMEA("$PBB50,042,-01.1,1.0,12345,10,1.3,0,-28*74", nmea_info));
  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::CRUISE);

  delete device;
}

static void
TestCAI302()
{
  NullPort null;
  Device *device = cai302_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("!w,000,000,0000,500,01287,01020,-0668,191,199,191,000,000,100*44",
                        nmea_info));
  ok1(nmea_info.airspeed_available);
  ok1(nmea_info.total_energy_vario_available);
  ok1(!nmea_info.engine_noise_level_available);

  ok1(device->ParseNMEA("$PCAID,N,500,0,*14", nmea_info));
  ok1(nmea_info.engine_noise_level_available);
  ok1(nmea_info.engine_noise_level == 0);

  /* pressure altitude enabled (PCAID) */
  ok1(device->ParseNMEA("$PCAID,N,500,0,*14", nmea_info));
  ok1(nmea_info.pressure_altitude_available);
  ok1(between(nmea_info.pressure_altitude, 499, 501));

  /* ENL */
  ok1(device->ParseNMEA("$PCAID,N,500,100,*15", nmea_info));
  ok1(nmea_info.engine_noise_level_available);
  ok1(nmea_info.engine_noise_level == 100);

  /* baro altitude enabled */
  ok1(device->ParseNMEA("!w,000,000,0000,500,01287,01020,-0668,191,199,191,000,000,100*44",
                        nmea_info));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 287));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, -6.68));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -0.463));

  /* PCAID should not override !w */
  ok1(device->ParseNMEA("$PCAID,N,500,0,*14", nmea_info));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 287));

  /* MC, ballast, bugs */
  ok1(device->ParseNMEA("!w,0,0,0,0,0,0,0,0,0,0,10,50,90*56", nmea_info));
  ok1(nmea_info.settings.mac_cready_available);
  ok1(equals(nmea_info.settings.mac_cready, 0.5144444444444444));
  ok1(nmea_info.settings.ballast_fraction_available);
  ok1(equals(nmea_info.settings.ballast_fraction, 0.5));
  ok1(nmea_info.settings.bugs_available);
  ok1(equals(nmea_info.settings.bugs, 0.9));

  delete device;
}

static void
TestCAI302DirectAltitudeMerge()
{
  NullPort null;
  Device *device = cai302_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo cai;
  cai.Reset();
  cai.clock = TimeStamp{FloatDuration{1}};
  cai.alive.Update(cai.clock);

  ok1(device->ParseNMEA("$PCAID,N,+00427,004,128*04", cai));
  ok1(device->ParseNMEA(
        "!w,000,000,0000,500,01454,01016,00520,200,200,200,"
        "030,000,100*5B", cai));
  ok1(cai.pressure_altitude_available &&
      equals(cai.pressure_altitude, 427));
  ok1(cai.baro_altitude_available && equals(cai.baro_altitude, 454));
  ok1(cai.settings.qnh_available &&
      equals(cai.settings.qnh.GetHectoPascal(), 1016.));

  NMEAInfo flarm;
  flarm.Reset();
  flarm.clock = TimeStamp{FloatDuration{1}};
  flarm.alive.Update(flarm.clock);
  flarm.ProvideWeakPressureAltitude(400);

  MoreData merged;
  merged.Reset();
  merged.Complement(flarm);
  merged.Complement(cai);
  ok1(equals(merged.pressure_altitude, 427));
  ok1(equals(merged.baro_altitude, 454));
  ok1(merged.ambient_pressure_qnh_available &&
      equals(merged.ambient_pressure_qnh.GetHectoPascal(), 1016.));
  ok1(!merged.pressure_altitude_weak);

  delete device;
}

static void
TestCProbe()
{
  NullPort null;
  Device *device = c_probe_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PCPROBE,T,FD92,FF93,00D9,FD18,017E,FEDB,0370,0075,00D6,0064,001C,000000,,",
                        nmea_info));
  ok1(nmea_info.attitude.pitch_angle_available);
  ok1(equals(nmea_info.attitude.pitch_angle, 25.6034467702));
  ok1(nmea_info.attitude.bank_angle_available);
  ok1(equals(nmea_info.attitude.bank_angle, -11.9963939863));
  ok1(nmea_info.attitude.heading_available);
  ok1(equals(nmea_info.attitude.heading, 257.0554705429));
  ok1(nmea_info.acceleration.available);
  ok1(nmea_info.acceleration.real);
  ok1(equals(nmea_info.acceleration.g_load, 1.0030817514));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(),
             Temperature::FromCelsius(11.7).ToKelvin()));
  ok1(nmea_info.humidity_available);
  ok1(equals(nmea_info.humidity, 21.4));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 100.0));
  ok1(nmea_info.dyn_pressure_available);
  ok1(equals(nmea_info.dyn_pressure.GetPascal(), 2.8));

  delete device;
}

static void
TestEye()
{
  NullPort null;
  std::unique_ptr<Device> device(eye_driver.CreateOnPort(dummy_config, null));
  ok1(device);

  NMEAInfo nmea_info;


  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PEYA,1015.5,1020.5,3499,1012.3,265,12,176,+05.4,+15.2,095,1650,+05.1,+3.9*3a",
                        nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetHectoPascal(), 1015.5));
  ok1(nmea_info.pitot_pressure_available);
  ok1(equals(nmea_info.pitot_pressure.GetHectoPascal(), 1020.5));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 3499));
  ok1(nmea_info.settings.qnh_available);
  ok1(equals(nmea_info.settings.qnh.GetHectoPascal(), 1012.3));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 265));
  ok1(equals(nmea_info.external_wind.norm,
             Units::ToSysUnit(12, Unit::KILOMETER_PER_HOUR)));
  ok1(nmea_info.airspeed_available);
  ok1(nmea_info.airspeed_real);
  ok1(equals(nmea_info.true_airspeed,
             Units::ToSysUnit(176, Unit::KILOMETER_PER_HOUR)));
  ok1(nmea_info.noncomp_vario_available);
  ok1(equals(nmea_info.noncomp_vario, 5.4));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(),
             Temperature::FromCelsius(15.2).ToKelvin()));
  ok1(nmea_info.humidity_available);
  ok1(equals(nmea_info.humidity, 95));


  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PEYI,+110,+020,+135,+130,+140,+0.12,+1.03,+9.81,+12,248,246,+02.3,*16",
                        nmea_info));
  ok1(nmea_info.attitude.bank_angle_available);
  ok1(equals(nmea_info.attitude.bank_angle, 110));
  ok1(nmea_info.attitude.pitch_angle_available);
  ok1(equals(nmea_info.attitude.pitch_angle, 20));
  ok1(nmea_info.attitude.heading_available);
  ok1(equals(nmea_info.attitude.heading, 248));
  ok1(nmea_info.acceleration.available);
  ok1(nmea_info.acceleration.real);
  ok1(equals(nmea_info.acceleration.g_load, 9.864654074));
}

static void
TestFlymasterF1()
{
  NullPort null;
  Device *device = flymaster_f1_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$VARIO,999.98,-12,12.4,12.7,0,21.3,25.5*66",
                        nmea_info));
  ok1(!nmea_info.airspeed_available);
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -1.2));
  ok1(!nmea_info.voltage_available);
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(),
             Temperature::FromCelsius(21.3).ToKelvin()));
  ok1(!nmea_info.baro_altitude_available);
  ok1(!nmea_info.pressure_altitude_available);
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 99998));

  ok1(device->ParseNMEA("$VARIO,999.98,-12,12.4,12.7,1,21.3,25.5*67",
                        nmea_info));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 12.4));

  ok1(device->ParseNMEA("$VARIO,999.98,-12,12.4,12.7,2,21.3,25.5*64",
                        nmea_info));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 12.7));

  delete device;
}

static void
TestFlyNet()
{
  NullPort null;
  Device *device = flynet_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("_PRS 00017CBA", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 97466));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("_PRS 00018BCD", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 101325));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("_BAT 0", nmea_info));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 0));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("_BAT 7", nmea_info));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 70));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("_BAT A", nmea_info));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 100));

  delete device;
}

static void
TestFlytec()
{
  NullPort null;
  Device *device = flytec_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$BRSF,063,-013,-0035,1,193,00351,535,485*33",
                        nmea_info));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 17.5));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$VMVABD,1234.5,M,0547.0,M,-0.0,,,MS,63.0,KH,22.4,C*51",
                        nmea_info));
  ok1(nmea_info.gps_altitude_available);
  ok1(equals(nmea_info.gps_altitude, 1234.5));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 547.0));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 17.5));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(), 295.55));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$FLYSEN,,,,,,,,,V,,101450,02341,0334,02000,,,,,,,,,*72",
                        nmea_info));
  ok1(!nmea_info.date_time_utc.IsDatePlausible());
  ok1(!nmea_info.time_available);
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 101450));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 2341));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 3.34));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 200));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$FLYSEN,,,,,,,,,,V,,101450,02341,0334,02000,,,,,,,,,*5e",
                        nmea_info));
  ok1(!nmea_info.date_time_utc.IsDatePlausible());
  ok1(!nmea_info.time_available);
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 101450));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 2341));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 3.34));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 200));
  ok1(!nmea_info.battery_level_available);
  ok1(!nmea_info.temperature_available);

  ok1(!device->ParseNMEA("$FLYSEN,,,,,,,,,,,,,,,,,,,,*5e", nmea_info));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$FLYSEN,241211,201500,4700.840,N,00818.457,E,092,"
                        "01100,01234,A,09,097517,01321,-001,01030,P,023,,038,"
                        "088,00090,00088,800,,*29", nmea_info));
  ok1(nmea_info.date_time_utc.IsDatePlausible());
  ok1(nmea_info.date_time_utc.day == 24);
  ok1(nmea_info.date_time_utc.month == 12);
  ok1(nmea_info.date_time_utc.year == 2011);
  ok1(nmea_info.time_available);
  ok1(nmea_info.date_time_utc.hour == 20);
  ok1(nmea_info.date_time_utc.minute == 15);
  ok1(nmea_info.date_time_utc.second == 00);
  ok1(nmea_info.location_available);
  ok1(equals(nmea_info.location, 47.014, 8.307616667));
  ok1(nmea_info.track_available);
  ok1(equals(nmea_info.track, 92));
  ok1(nmea_info.ground_speed_available);
  ok1(equals(nmea_info.ground_speed, 110));
  ok1(nmea_info.gps_altitude_available);
  ok1(equals(nmea_info.gps_altitude, 1234));
  ok1(nmea_info.gps.satellites_used_available);
  ok1(nmea_info.gps.satellites_used == 9);
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 97517));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 1321));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -0.01));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 103));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, (88.0 + 38.0) / 2));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(),
             Temperature::FromCelsius(23).ToKelvin()));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$FLYSEN,241211,201500,4700.840,N,00818.457,E,092,"
                        "01100,01234,V,09,097517,01321,-001,01030,P,023,017,038,"
                        ",00090,00088,800,,*38", nmea_info));
  ok1(nmea_info.date_time_utc.IsDatePlausible());
  ok1(nmea_info.date_time_utc.day == 24);
  ok1(nmea_info.date_time_utc.month == 12);
  ok1(nmea_info.date_time_utc.year == 2011);
  ok1(nmea_info.time_available);
  ok1(nmea_info.date_time_utc.hour == 20);
  ok1(nmea_info.date_time_utc.minute == 15);
  ok1(nmea_info.date_time_utc.second == 00);
  ok1(!nmea_info.location_available);
  ok1(!nmea_info.track_available);
  ok1(!nmea_info.ground_speed_available);
  ok1(!nmea_info.gps_altitude_available);
  ok1(nmea_info.gps.satellites_used_available);
  ok1(nmea_info.gps.satellites_used == 9);
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetPascal(), 97517));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 1321));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -0.01));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 103));
  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level, 38.0));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(),
             Temperature::FromCelsius(17).ToKelvin()));

  delete device;
}

class ScriptPort final : public Port {
  std::string data;
  std::size_t pos = 0;

public:
  ScriptPort(const std::string &_data, DataHandler &handler) noexcept
    : Port(nullptr, handler), data(_data) {}

  PortState GetState() const noexcept override {
    return PortState::READY;
  }

  std::size_t Write(std::span<const std::byte> src) override {
    return src.size();
  }

  bool Drain() override { return true; }
  void Flush() override {}
  unsigned GetBaudrate() const noexcept override { return 0; }
  void SetBaudrate(unsigned) override {}

  bool StopRxThread() override { return true; }
  bool StartRxThread() override { return true; }

  std::size_t Read(std::span<std::byte> dest) override {
    std::size_t n = data.size() - pos;
    if (n > dest.size())
      n = dest.size();

    std::memcpy(dest.data(), data.data() + pos, n);
    pos += n;
    return n;
  }

  void WaitRead(std::chrono::steady_clock::duration) override {
    if (pos >= data.size())
      throw std::runtime_error{"End of script"};
  }

  bool IsEmpty() const noexcept {
    return pos == data.size();
  }
};

static void
TestFlytecFlightList()
{
  static constexpr unsigned num_flights = 129;

  std::string script;
  script.push_back('\x13'); /* XOFF */

  for (unsigned i = 0; i < num_flights; ++i)
    script += fmt::format("$PBRTL,{},{},24.03.04,08:23:15,03:23:15*00\r\n",
                          num_flights, i);

  script.push_back('\x11'); /* XON */

  NullDataHandler handler;
  ScriptPort port(script, handler);
  Device *device = flytec_driver.CreateOnPort(dummy_config, port);
  ok1(device != NULL);

  NullOperationEnvironment env;
  RecordedFlightList flight_list;
  ok1(device->ReadFlightList(flight_list, env));
  ok1(flight_list.size() == RecordedFlightList::capacity());
  ok1(port.IsEmpty());

  delete device;
}

static void
TestLoEFGREN()
{
  NullPort null;
  Device *device = loe_fgren_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  // Test positive vario (climb)
  ok1(device->ParseNMEA("$PLOF,250,80,150*32", nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 2.5));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.indicated_airspeed,
             Units::ToSysUnit(80, Unit::KILOMETER_PER_HOUR)));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(),
             Temperature::FromCelsius(15).ToKelvin()));

  // Test negative vario (sink) and negative temperature
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{2}};
  ok1(device->ParseNMEA("$PLOF,-150,60,-50*0E", nmea_info));
  ok1(equals(nmea_info.total_energy_vario, -1.5));
  ok1(equals(nmea_info.temperature.ToKelvin(),
             Temperature::FromCelsius(-5).ToKelvin()));

  // Test invalid sentences
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{3}};
  ok1(!device->ParseNMEA("$VARIO,999.98,-12*66", nmea_info));
  ok1(!device->ParseNMEA("$PLOF,250,80,150*FF", nmea_info));
  ok1(!nmea_info.total_energy_vario_available);

  delete device;
}

static void
TestLarus()
{
  NullPort null;
  Device *device = larus_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  // $PLARA attitude
  ok1(device->ParseNMEA("$PLARA,42.1,5.6,335.5*78", nmea_info));
  ok1(nmea_info.attitude.bank_angle_available);
  ok1(equals(nmea_info.attitude.bank_angle, 42.1));
  ok1(nmea_info.attitude.pitch_angle_available);
  ok1(equals(nmea_info.attitude.pitch_angle, 5.6));
  ok1(nmea_info.attitude.heading_available);
  ok1(equals(nmea_info.attitude.heading, 335.5));

  // $PLARB battery voltage (version < 0.1.4)
  ok1(device->ParseNMEA("$PLARB,13.00*4D", nmea_info));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 13.0));

  // $PLARB battery voltage and temperature (version >= 0.1.4)
  ok1(device->ParseNMEA("$PLARB,12.33,-23.8*5A", nmea_info));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 12.33));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToCelsius(), -23.8));

  // $PLARV tek vario, av_vario, baro height and tas (version < 0.1.4)
  ok1(device->ParseNMEA("$PLARV,1.90,1.96,1284,94*5D", nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 1.9));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 1284.0));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, Units::ToSysUnit(94, Unit::KILOMETER_PER_HOUR)));

  // $PLARV tek vario, av_vario, baro height, tas and gload (version >= 0.1.4)
  ok1(device->ParseNMEA("$PLARV,1.46,2.98,2608,90,002.23*6D", nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 1.46));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 2608.0));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, Units::ToSysUnit(90, Unit::KILOMETER_PER_HOUR)));
  ok1(nmea_info.acceleration.available);
  ok1(equals(nmea_info.acceleration.g_load, 2.23));

  // $PLARW wind
  ok1(device->ParseNMEA("$PLARW,73,23,A,A*5D", nmea_info));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 73.0));
  ok1(equals(nmea_info.external_wind.norm, Units::ToSysUnit(23, Unit::KILOMETER_PER_HOUR)));

  ok1(device->ParseNMEA("$PLARW,80,15,I,A*5C", nmea_info));
  ok1(nmea_info.external_instantaneous_wind_available);
  ok1(equals(nmea_info.external_instantaneous_wind.bearing, 80.0));
  ok1(equals(nmea_info.external_instantaneous_wind.norm,
             Units::ToSysUnit(15, Unit::KILOMETER_PER_HOUR)));

  // $PLARW wind, marked as invalid
  ok1(device->ParseNMEA("$PLARW,73,23,A,V*4A", nmea_info));
  ok1(!nmea_info.external_wind_available);
  ok1(device->ParseNMEA("$PLARW,80,15,I,V*4B", nmea_info));
  ok1(!nmea_info.external_instantaneous_wind_available);

  // $PLARS water ballast, bugs, mc, qnh, cir
  ok1(device->ParseNMEA("$PLARS,L,BAL,0.331*5C", nmea_info));
  ok1(nmea_info.settings.ballast_fraction_available);
  ok1(equals(nmea_info.settings.ballast_fraction, 0.331));
  ok1(device->ParseNMEA("$PLARS,L,BUGS,8*07", nmea_info));
  ok1(nmea_info.settings.bugs_available);
  ok1(equals(nmea_info.settings.bugs, 0.92));
  ok1(device->ParseNMEA("$PLARS,L,MC,1.8*15", nmea_info));
  ok1(nmea_info.settings.mac_cready_available);
  ok1(equals(nmea_info.settings.mac_cready, 1.8));
  ok1(device->ParseNMEA("$PLARS,L,QNH,1015.0*70", nmea_info));
  ok1(nmea_info.settings.qnh_available);
  ok1(equals(nmea_info.settings.qnh.GetHectoPascal(), 1015));
  ok1(device->ParseNMEA("$PLARS,L,CIR,1*55", nmea_info));
  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::CIRCLING);
  ok1(device->ParseNMEA("$PLARS,L,CIR,0*54", nmea_info));
  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::CRUISE);

  delete device;
}

static void
TestLeonardo()
{
  NullPort null;
  Device *device = leonardo_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$C,+2025,-7,+18,+25,+29,122,314,314,0,-356,+25,45,T*3D",
                        nmea_info));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 2025));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -0.07));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 5));
  ok1(nmea_info.netto_vario_available);
  ok1(equals(nmea_info.netto_vario, 2.5));

  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(), 302.15));

  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 45));
  ok1(equals(nmea_info.external_wind.norm, 6.94444444));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$c,+2025,-2,+18*5C", nmea_info));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 2025));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -0.02));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed,
             Units::ToSysUnit(18, Unit::KILOMETER_PER_HOUR)));
  ok1(!nmea_info.netto_vario_available);

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$D,+7,100554,+25,18,+31,,0,-356,+25,+11,115,96*6A",
                        nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 0.7));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetHectoPascal(), 1005.54));
  ok1(nmea_info.netto_vario_available);
  ok1(equals(nmea_info.netto_vario, 2.5));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 5));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(), 304.15));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PDGFTL1,2025,2000,250,-14,45,134,28,65,382,153*3D",
                        nmea_info));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 2025));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 2000));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 2.5));
  ok1(nmea_info.netto_vario_available);
  ok1(equals(nmea_info.netto_vario, -1.4));
  ok1(nmea_info.airspeed_available);
  ok1(nmea_info.airspeed_real);
  ok1(equals(nmea_info.indicated_airspeed,
             Units::ToSysUnit(45, Unit::KILOMETER_PER_HOUR)));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 65));
  ok1(equals(nmea_info.external_wind.norm, 7.777777));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 3.82));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PDGFTTL,2025,2000,250,-14*41", nmea_info));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 2025));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 2000));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 2.5));
  ok1(nmea_info.netto_vario_available);
  ok1(equals(nmea_info.netto_vario, -1.4));

  delete device;
}

static void
TestLevilAHRS()
{
  NullPort null;
  Device *device = levil_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  // All angles in tenth of degrees
  ok1(device->ParseNMEA("$RPYL,127,729,3215,99,88,1376,0,", nmea_info));
  ok1(nmea_info.attitude.bank_angle_available);
  ok1(equals(nmea_info.attitude.bank_angle, 12.7));
  ok1(nmea_info.attitude.pitch_angle_available);
  ok1(equals(nmea_info.attitude.pitch_angle, 72.9));
  ok1(nmea_info.attitude.heading_available);
  ok1(equals(nmea_info.attitude.heading, 321.5));
  ok1(nmea_info.acceleration.available);
  ok1(nmea_info.acceleration.real);
  ok1(equals(nmea_info.acceleration.g_load, 1.376));

  // speed in kn, alt in ft, vs in ft/min
  ok1(device->ParseNMEA("$APENV1,94,1500,0,0,0,0,", nmea_info));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.indicated_airspeed, 48.357777777));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 457.2));
  // vertical speed not implemented

  delete device;
}


static void
TestLX(const struct DeviceRegister &driver, bool condor=false, bool reciprocal_wind=false)
{
  NullPort null;
  Device *device = driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* empty sentence */
  ok1(device->ParseNMEA("$LXWP0,N,,,,,,,,,,,*6d", nmea_info));
  ok1(!nmea_info.pressure_altitude_available);
  ok1(!nmea_info.baro_altitude_available);
  ok1(!nmea_info.airspeed_available);
  ok1(!nmea_info.total_energy_vario_available);
  ok1(!nmea_info.external_wind_available);


  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* altitude and wind */
  ok1(device->ParseNMEA("$LXWP0,N,,1266.5,,,,,,,,248,23.1*55", nmea_info));

  if (condor) {
    ok1(!nmea_info.pressure_altitude_available);
    ok1(nmea_info.baro_altitude_available);
    ok1(equals(nmea_info.baro_altitude, 1266.5));
    ok1(equals(nmea_info.external_wind.bearing, reciprocal_wind ? 68 : 248));
  } else {
    ok1(nmea_info.pressure_altitude_available);
    ok1(!nmea_info.baro_altitude_available);
    ok1(equals(nmea_info.pressure_altitude, 1266.5));
  }

  ok1(!nmea_info.airspeed_available);
  ok1(!nmea_info.total_energy_vario_available);

  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.norm, 23.1 / 3.6));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* airspeed and vario available */
  if (condor)
    ok1(device->ParseNMEA("$LXWP0,Y,222.3,1665.5,1.71,,,,,,239,174,10.1*47",
                          nmea_info));
  else
    ok1(device->ParseNMEA("$LXWP0,Y,222.3,1665.5,1.71,1.71,1.71,1.71,1.71,1.71,239,174,10.1*5E",
                          nmea_info));
  ok1((bool)nmea_info.pressure_altitude_available == !condor);
  ok1((bool)nmea_info.baro_altitude_available == condor);
  ok1(equals(condor ? nmea_info.baro_altitude : nmea_info.pressure_altitude,
             1665.5));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 222.3/3.6));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 1.71));

  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.norm, 10.1 / 3.6));
  ok1(equals(nmea_info.external_wind.bearing, reciprocal_wind ? 354 : 174));

  if (!condor) {
    /* Partial six-slot vario with airspeed: still TE (#2763). */
    nmea_info.Reset();
    nmea_info.clock = TimeStamp{FloatDuration{1}};
    ok1(device->ParseNMEA("$LXWP0,Y,222.3,1665.5,1.71,,,,,,239,174,10.1*47",
                          nmea_info));
    ok1(nmea_info.pressure_altitude_available);
    ok1(equals(nmea_info.pressure_altitude, 1665.5));
    ok1(nmea_info.airspeed_available);
    ok1(nmea_info.total_energy_vario_available);
    ok1(equals(nmea_info.total_energy_vario, 1.71));
    ok1(nmea_info.external_wind_available);

    /* BlueFly LX mode: no airspeed — uncompensated, not TE. */
    nmea_info.Reset();
    nmea_info.clock = TimeStamp{FloatDuration{1}};
    ok1(device->ParseNMEA("$LXWP0,N,,119.9,0.16,,,,,,259,,*64",
                          nmea_info));
    ok1(nmea_info.pressure_altitude_available);
    ok1(equals(nmea_info.pressure_altitude, 119.9));
    ok1(!nmea_info.airspeed_available);
    ok1(!nmea_info.total_energy_vario_available);
    ok1(nmea_info.noncomp_vario_available);
    ok1(equals(nmea_info.noncomp_vario, 0.16));
  }


  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* airspeed without altitude */
  ok1(device->ParseNMEA("$LXWP0,Y,222.3,,,,,,,,,,*55",
                        nmea_info));
  ok1(!nmea_info.pressure_altitude_available);
  ok1(!nmea_info.baro_altitude_available);
  // TODO: indicated airspeed shouldn't be available without altitude
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 222.3/3.6));
  ok1(equals(nmea_info.indicated_airspeed, 222.3/3.6));


  if (!condor) {
    ok1(device->ParseNMEA("$LXWP2,1.7,1.1,5,,,,*3e", nmea_info));
    ok1(nmea_info.settings.mac_cready_available);
    ok1(equals(nmea_info.settings.mac_cready, 1.7));
    ok1(nmea_info.settings.ballast_overload_available);
    ok1(equals(nmea_info.settings.ballast_overload, 1.1));
    ok1(nmea_info.settings.bugs_available);
    ok1(equals(nmea_info.settings.bugs, 0.95));
    ok1(!nmea_info.settings.volume_available);

    ok1(device->ParseNMEA("$LXWP2,,,,,,,76*0c", nmea_info));
    ok1(nmea_info.settings.volume_available);
    ok1(nmea_info.settings.volume == 76);


    nmea_info.Reset();
    nmea_info.clock = TimeStamp{FloatDuration{1}};

    // Test LX160 (sw 3.04) variant (different bugs notation)
    ok1(device->ParseNMEA("$LXWP2,1.1,1.00,1.00,2.14,-3.87,2.38*3E", nmea_info));
    ok1(nmea_info.settings.mac_cready_available);
    ok1(equals(nmea_info.settings.mac_cready, 1.1));
    ok1(nmea_info.settings.ballast_overload_available);
    ok1(equals(nmea_info.settings.ballast_overload, 1.0));
    ok1(nmea_info.settings.bugs_available);
    ok1(equals(nmea_info.settings.bugs, 1.0));
    ok1(!nmea_info.settings.volume_available);

    ok1(device->ParseNMEA("$LXWP2,1.1,1.50,1.10,1.83,-3.87,2.91*34", nmea_info));
    ok1(nmea_info.settings.mac_cready_available);
    ok1(equals(nmea_info.settings.mac_cready, 1.1));
    ok1(nmea_info.settings.ballast_overload_available);
    ok1(equals(nmea_info.settings.ballast_overload, 1.5));
    ok1(nmea_info.settings.bugs_available);
    ok1(equals(nmea_info.settings.bugs, 0.9));
    ok1(!nmea_info.settings.volume_available);

    ok1(device->ParseNMEA("$LXWP2,0.0,1.20,1.05,2.00,-3.87,2.61*30", nmea_info));
    ok1(nmea_info.settings.mac_cready_available);
    ok1(equals(nmea_info.settings.mac_cready, 0.0));
    ok1(nmea_info.settings.ballast_overload_available);
    ok1(equals(nmea_info.settings.ballast_overload, 1.2));
    ok1(nmea_info.settings.bugs_available);
    ok1(equals(nmea_info.settings.bugs, 0.95));
    ok1(!nmea_info.settings.volume_available);

    ok1(device->ParseNMEA("$LXWP2,1.5,1.00,2.5,2.14,-3.87,2.38*0C", nmea_info));
    ok1(nmea_info.settings.mac_cready_available);
    ok1(equals(nmea_info.settings.mac_cready, 1.5));
    ok1(nmea_info.settings.ballast_overload_available);
    ok1(equals(nmea_info.settings.ballast_overload, 1.0));
    ok1(nmea_info.settings.bugs_available);
    ok1(equals(nmea_info.settings.bugs, 0.975));
    ok1(!nmea_info.settings.volume_available);


    nmea_info.Reset();
    nmea_info.clock = TimeStamp{FloatDuration{1}};

    LXDevice &lx_device = *(LXDevice *)device;
    ok1(!lx_device.IsV7());
    ok1(!lx_device.IsNano());
    ok1(!lx_device.IsLX16xx());
    ok1(!lx_device.IsSVario());

    lx_device.ResetDeviceDetection();
    ok1(device->ParseNMEA("$LXWP1,V7,12345,1.0,1.0,12345*6f", nmea_info));
    ok1(lx_device.IsV7());
    ok1(!lx_device.IsNano());
    ok1(!lx_device.IsLX16xx());
    ok1(!lx_device.IsSVario());

    lx_device.ResetDeviceDetection();
    ok1(device->ParseNMEA("$LXWP1,NANO,12345,1.0,1.0,12345*00", nmea_info));
    ok1(!lx_device.IsV7());
    ok1(lx_device.IsNano());
    ok1(!lx_device.IsLX16xx());
    ok1(!lx_device.IsSVario());

    lx_device.ResetDeviceDetection();
    ok1(device->ParseNMEA("$LXWP1,NINC,12345,1.0,1.0,12345*04", nmea_info));
    ok1(!lx_device.IsV7());
    ok1(!lx_device.IsNano());
    ok1(!lx_device.IsLX16xx());
    ok1(lx_device.IsSVario());

    lx_device.ResetDeviceDetection();
    ok1(device->ParseNMEA("$LXWP1,S8x,12345,1.0,1.0,12345*1D", nmea_info));
    ok1(!lx_device.IsV7());
    ok1(!lx_device.IsNano());
    ok1(!lx_device.IsLX16xx());
    ok1(lx_device.IsSVario());

    lx_device.ResetDeviceDetection();
    ok1(device->ParseNMEA("$LXWP1,1606,4294967295,1.90,1.00,4294967295*06", nmea_info));
    ok1(!lx_device.IsV7());
    ok1(!lx_device.IsNano());
    ok1(lx_device.IsLX16xx());
    ok1(!lx_device.IsSVario());

    ok1(nmea_info.device.product == "1606");
    ok1(nmea_info.device.serial == "4294967295");
    ok1(nmea_info.device.software_version == "1.90");
    ok1(nmea_info.device.hardware_version == "1.00");


    ok1(device->ParseNMEA("$LXWP3,47.76,0,2.0,5.0,15,30,2.5,1.0,0,100,0.1,,0*08", nmea_info));
    ok1(nmea_info.settings.qnh_available);
    ok1(equals(nmea_info.settings.qnh.GetHectoPascal(), 1015));
    ok1(nmea_info.settings.vario_filter_period_available);
    ok1(equals(nmea_info.settings.vario_filter_period, 2.0));
  }

  delete device;
}

static void
TestCondor3UDP()
{
  NullPort null_port;
  Device *device = condor3_udp_driver.CreateOnPort(dummy_config, null_port);
  ok1(device != nullptr);

  NMEAInfo info;
  unsigned step = 0;

  auto next_step = [&]() {
    info.Reset();
    ++step;
    info.clock = TimeStamp{FloatDuration{step}};
    info.alive.Update(info.clock);
  };

  next_step();

  ok1(!device->ParseNMEA("", info));
  ok1(!device->ParseNMEA("noline", info));
  ok1(!device->ParseNMEA("=-1", info));
  ok1(!device->ParseNMEA("key=", info));
  ok1(!device->ParseNMEA("x=1 junk", info));

  next_step();
  ok1(device->ParseNMEA("vario=3.25", info));
  ok1(info.noncomp_vario_available);
  ok1(equals(info.noncomp_vario, 3.25));

  next_step();
  ok1(device->ParseNMEA("nettovario=0.75", info));
  ok1(info.netto_vario_available);
  ok1(equals(info.netto_vario, 0.75));

  next_step();
  ok1(device->ParseNMEA("MC=1.75", info));
  ok1(info.settings.mac_cready_available);
  ok1(equals(info.settings.mac_cready, 1.75));

  next_step();
  ok1(device->ParseNMEA("water=42.5", info));
  ok1(info.settings.ballast_litres_available);
  ok1(equals(info.settings.ballast_litres, 42.5));

  next_step();
  ok1(device->ParseNMEA("gforce=1.5", info));
  ok1(info.acceleration.available);
  ok1(equals(info.acceleration.g_load, 1.5));

  next_step();
  ok1(device->ParseNMEA("radiofrequency=123.5", info));
  ok1(info.settings.has_active_frequency);
  ok1(info.settings.active_frequency.GetKiloHertz() == 123500u);

  next_step();
  ok1(device->ParseNMEA("bank=0.5", info));
  ok1(info.attitude.bank_angle_available);
  ok1(equals(info.attitude.bank_angle.Radians(), -0.5));

  next_step();
  ok1(device->ParseNMEA("pitch=0.25", info));
  ok1(info.attitude.pitch_angle_available);
  ok1(equals(info.attitude.pitch_angle.Radians(), 0.25));

  delete device;
}

static bool
FindPflaaRelativeVertical(const Condor3SpectateBuilder::Lines &lines,
                          int &rel_v) noexcept
{
  for (const auto &line : lines) {
    int alarm, north, east, vertical;
    if (sscanf(line.c_str(), "$PFLAA,%d,%d,%d,%d,",
               &alarm, &north, &east, &vertical) == 4) {
      rel_v = vertical;
      return true;
    }
  }

  return false;
}

static void
WriteSpectateJson(Path path)
{
  static constexpr char json[] =
    "["
    "{\"ID\":\"1\",\"CN\":\"AA\","
    "\"latitude\":\"N45.000000\",\"longitude\":\"E013.000000\","
    "\"altitude\":\"1000\",\"speed\":\"100\",\"heading\":\"90\","
    "\"vario\":\"0\"},"
    "{\"ID\":\"2\",\"CN\":\"BB\","
    "\"latitude\":\"N45.000000\",\"longitude\":\"E013.000000\","
    "\"altitude\":\"1100\",\"speed\":\"100\",\"heading\":\"90\","
    "\"vario\":\"0\"}"
    "]";

  FileOutputStream fos(path, FileOutputStream::Mode::CREATE);
  fos.Write(AsBytes(std::string_view{json}));
  fos.Commit();
}

static void
TestCondor3Spectate()
{
  const auto json_path =
    AllocatedPath::Build(GetPrimaryDataPath(), "spectate.json");
  WriteSpectateJson(json_path);

  Condor3SpectateBuilder::Lines lines;
  ok1(Condor3SpectateBuilder::Build(json_path, "AA", lines));
  int rel_v = 0;
  ok1(FindPflaaRelativeVertical(lines, rel_v));
  ok1(rel_v == 100);

  /* GPS 41 m below Spectate own-ship used to lift every target by
     that geoid offset.  Relative vertical must stay Spectate-to-Spectate. */
  Condor3SpectateReference live_ref;
  live_ref.latitude = 45;
  live_ref.longitude = 13;
  live_ref.altitude = 959;
  live_ref.defined = true;
  lines.clear();
  ok1(Condor3SpectateBuilder::Build(json_path, "AA", lines, &live_ref));
  ok1(FindPflaaRelativeVertical(lines, rel_v));
  ok1(rel_v == 100);

  NullPort null_port;
  Device *device = condor3_spectate_driver.CreateOnPort(dummy_config,
                                                       null_port);
  ok1(device != nullptr);
  auto *spectate = dynamic_cast<Condor3SpectateDevice *>(device);
  ok1(spectate != nullptr);
  if (spectate == nullptr) {
    skip(2, 0, "Condor3SpectateDevice missing");
    delete device;
    return;
  }

  MoreData basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  basic.location = GeoPoint(Angle::Degrees(13), Angle::Degrees(45));
  basic.location_available.Update(basic.clock);
  basic.gps_altitude = 959;
  basic.gps_altitude_available.Update(basic.clock);
  basic.ProvideBaroAltitudeTrue(1000);

  DerivedInfo calculated{};
  spectate->OnCalculatedUpdate(basic, calculated);
  ok1(spectate->GetLiveReference().defined);
  ok1(equals(spectate->GetLiveReference().altitude, 1000));

  delete device;
}

static void
TestXCVario()
{
  NullPort null;
  Device *device = xcv_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  // $PXCV protocol version 1 (with ballast)
  ok1(device->ParseNMEA("!xcv,version,1*26", nmea_info));

  ok1(device->ParseNMEA(
      "$PXCV,1.23,2.5,05,1.20,0,15.3,1013.2,1012.8,3.4,-1.2,0.98,0.02,1.01*08",
      nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 1.23));
  ok1(nmea_info.settings.mac_cready_available);
  ok1(equals(nmea_info.settings.mac_cready, 2.5));
  ok1(nmea_info.settings.bugs_available);
  ok1(equals(nmea_info.settings.bugs, 0.95)); // 5% degradation
  ok1(nmea_info.settings.ballast_overload_available);
  ok1(equals(nmea_info.settings.ballast_overload, 1.20));
  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::CRUISE);
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToCelsius(), 15.3));
  ok1(nmea_info.settings.qnh_available);
  ok1(equals(nmea_info.settings.qnh.GetHectoPascal(), 1013.2));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetHectoPascal(), 1012.8));

  // $PXCV protocol version 2 (no ballast)
  ok1(device->ParseNMEA("!xcv,version,2*25", nmea_info));

  ok1(device->ParseNMEA(
      "$PXCV,-0.1,0.50,0,,1,27.4,1023.7,956.0,0.0,0.5,31.9,0.70,0.01,1.13*2C",
      nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -0.1));
  ok1(nmea_info.settings.mac_cready_available);
  ok1(equals(nmea_info.settings.mac_cready, 0.5));
  ok1(nmea_info.settings.bugs_available);
  ok1(equals(nmea_info.settings.bugs, 1.0)); // 0% degradation
  ok1(!nmea_info.settings
           .ballast_fraction_available); // Not available in protocol v2
  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::CIRCLING);
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToCelsius(), 27.4));
  ok1(nmea_info.settings.qnh_available);
  ok1(equals(nmea_info.settings.qnh.GetHectoPascal(), 1023.7));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetHectoPascal(), 956.0));

  delete device;
}

static void
TestLXEos()
{
  NullPort null;
  Device *device = lx_eos_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$LXWP0,N,0.0,262.6,0.01,0.01,0.01,0.01,0.01,0.01,,,259,2.7*54",
                        nmea_info));

  // alt_offset is not yet known, baro altitude should be provided
  ok1(!nmea_info.pressure_altitude_available);
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 262.6));

  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 0.0));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 0.01));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.norm, 2.7 / 3.6));
  ok1(equals(nmea_info.external_wind.bearing, 259));

  ok1(device->ParseNMEA("$LXWP1,LX Eos,34949,1.7,1.4*7f", nmea_info));
  ok1(nmea_info.device.product == "LX Eos");
  ok1(nmea_info.device.serial == "34949");
  ok1(nmea_info.device.software_version == "1.7");
  ok1(nmea_info.device.hardware_version == "1.4");

  ok1(device->ParseNMEA("$LXWP2,1.5,1.11,13,2.96,-3.03,1.35,45*02", nmea_info));
  ok1(nmea_info.settings.mac_cready_available);
  ok1(equals(nmea_info.settings.mac_cready, 1.5));
  ok1(nmea_info.settings.bugs_available);
  ok1(equals(nmea_info.settings.bugs, 0.87));
  // Ballast won't be available, because driver doesn't know the polar

  ok1(device->ParseNMEA("$LXWP3,105,2,5.0,0,29,20,10.0,1.3,1,120,0,KA6e,0*70", nmea_info));
  ok1(nmea_info.settings.qnh_available);
  ok1(equals(nmea_info.settings.qnh.GetHectoPascal(), 1017));

  nmea_info.Reset();
  ok1(device->ParseNMEA("$LXWP0,N,0.0,260,,,,,,,,,,*5b",
                        nmea_info));
  // alt_offset and device type is known, pressure altitude should be provided
  ok1(nmea_info.pressure_altitude_available);
  ok1(!nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 260 - 32));

  nmea_info.Reset();
  ok1(device->ParseNMEA("$LXWP1,LX Era,34949,1.5,1.4*72", nmea_info));
  ok1(device->ParseNMEA("$LXWP0,N,0.0,260,,,,,,,,,,*5B",
                        nmea_info));
  // alt_offset is known, but device with firmware bug is connected, providing baro altitude
  ok1(!nmea_info.pressure_altitude_available);
  ok1(nmea_info.baro_altitude_available);

  delete device;
}

/**
 * A #ReplyPort that records the raw bytes written by the LX Eos driver
 * and acknowledges each message.
 */
class LXEosPort final : public ReplyPort {
public:
  std::string written;

  LXEosPort() noexcept : ReplyPort("") {}

  std::size_t Write(std::span<const std::byte> src) override {
    written.append(reinterpret_cast<const char *>(src.data()), src.size());
    reply += '\x06';
    return src.size();
  }
};

/**
 * Names that do not fit into their field must not be cut in the middle
 * of a UTF-8 sequence (#2188).
 */
static void
TestLXEosDeclare()
{
  LoggerSettings logger_settings{};
  logger_settings.pilot_name = "Marie-Louise Andr\xc3\xa9";
  Declaration declaration(logger_settings, Plane{}, nullptr);

  Waypoint wp(GeoPoint(Angle::Degrees(7.7), Angle::Degrees(51.05)));
  for (const char *name : {"Altenst\xc3\xa4" "dt", "Hallst\xc3\xa4tt",
                           "Foo", "Foo\xb0", "1234567\xb0X"}) {
    wp.name = name;
    declaration.Append(wp);
  }

  LXEosPort port;
  std::unique_ptr<Device> device{lx_eos_driver.CreateOnPort(dummy_config,
                                                            port)};
  NullOperationEnvironment env;
  ok1(device->Declare(declaration, nullptr, env));

  if (!ok1(port.written.size() >= sizeof(EosDeclarationStruct))) {
    skip(6, 0, "no declaration was sent");
    return;
  }

  const auto &data =
    *reinterpret_cast<const EosDeclarationStruct *>(port.written.data());

  /* the limit is inside the last letter: drop all of it */
  ok1(std::string_view(data.pilot, sizeof(data.pilot)) ==
      "Marie-Louise Andr \0"sv);
  ok1(std::string_view(data.name[1], sizeof(data.name[1])) ==
      "Altenst \0"sv);

  /* the limit is right after a two-byte letter: keep it */
  ok1(std::string_view(data.name[2], sizeof(data.name[2])) ==
      "Hallst\xc3\xa4\0"sv);

  /* a short name is padded with spaces */
  ok1(std::string_view(data.name[3], sizeof(data.name[3])) ==
      "Foo     \0"sv);

  /* names that are not valid UTF-8 are copied byte by byte */
  ok1(std::string_view(data.name[4], sizeof(data.name[4])) ==
      "Foo\xb0    \0"sv);
  ok1(std::string_view(data.name[5], sizeof(data.name[5])) ==
      "1234567\xb0\0"sv);
}

static void
TestLXV7()
{
  NullPort null;
  Device *device = lx_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  basic.alive.Update(basic.clock);

  LXDevice &lx_device = *(LXDevice *)device;
  lx_device.ResetDeviceDetection();

  ok1(device->ParseNMEA("$PLXVF,,1.00,0.87,-0.12,-0.25,90.2,244.3,*64", basic));
  ok1(basic.total_energy_vario_available);
  ok1(equals(basic.total_energy_vario, -0.25));
  ok1(basic.airspeed_available);
  ok1(equals(basic.indicated_airspeed, 90.2));
  ok1(basic.pressure_altitude_available);
  ok1(equals(basic.pressure_altitude, 244.3));
  ok1(basic.acceleration.available);
  ok1(equals(basic.acceleration.g_load, 1.331));

  /* After $PLXVF, $LXWP0 must not overwrite pressure altitude or TE vario
     (ALTOFF-adjusted LXWP0 altitude vs raw PLXVF PressAlt, #2754). */
  basic.clock = TimeStamp{FloatDuration{2}};
  ok1(device->ParseNMEA("$LXWP0,Y,222.3,1665.5,1.71,1.71,1.71,1.71,1.71,1.71,239,174,10.1*5E",
                        basic));
  ok1(basic.pressure_altitude_available);
  ok1(equals(basic.pressure_altitude, 244.3));
  ok1(basic.total_energy_vario_available);
  ok1(equals(basic.total_energy_vario, -0.25));
  ok1(basic.airspeed_available);
  ok1(basic.external_wind_available);

  basic.clock = TimeStamp{FloatDuration{3}};
  ok1(device->ParseNMEA("$PLXVS,23.1,0,12.3,*71", basic));
  ok1(basic.temperature_available);
  ok1(equals(basic.temperature.ToKelvin(), 296.25));
  ok1(basic.switch_state.flight_mode == SwitchState::FlightMode::CIRCLING);
  ok1(basic.voltage_available);
  ok1(equals(basic.voltage, 12.3));

  delete device;
}

static void
TestLXV7POLAR()
{
  NullPort null;
  Device *device = lx_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};

  LXDevice &lx_device = *(LXDevice *)device;
  lx_device.ResetDeviceDetection();

  /* Test POLAR sentence parsing with all fields */
  ok1(device->ParseNMEA("$PLXV0,POLAR,W,1.780,-3.030,1.930,30.0,292,600,265,90,LS 7,0*21", basic));

  /* LX_V = 100 km/h = 27.778 m/s; a_si = a_lx / LX_V^2, b_si = b_lx / LX_V */
  constexpr double LX_V = 100.0 / 3.6;
  ok1(basic.settings.polar_coefficients_available);
  ok1(equals(basic.settings.polar_a, 1.780 / (LX_V * LX_V)));
  ok1(equals(basic.settings.polar_b, -3.030 / LX_V));
  ok1(equals(basic.settings.polar_c, 1.930));

  ok1(basic.settings.polar_load_available);
  ok1(equals(basic.settings.polar_load, 30.0));

  ok1(basic.settings.polar_reference_mass_available);
  ok1(equals(basic.settings.polar_reference_mass, 292.0));

  ok1(basic.settings.polar_maximum_mass_available);
  ok1(equals(basic.settings.polar_maximum_mass, 600.0));

  ok1(basic.settings.polar_empty_weight_available);
  ok1(equals(basic.settings.polar_empty_weight, 265.0));

  ok1(basic.settings.polar_pilot_weight_available);
  ok1(equals(basic.settings.polar_pilot_weight, 90.0));

  /* Test POL variant */
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{2}};
  ok1(device->ParseNMEA("$PLXV0,POL,W,1.240,-1.960,1.280,36.0,400,600,325,70,LS 8,0*3A", basic));

  ok1(basic.settings.polar_coefficients_available);
  ok1(equals(basic.settings.polar_a, 1.240 / (LX_V * LX_V)));
  ok1(equals(basic.settings.polar_b, -1.960 / LX_V));
  ok1(equals(basic.settings.polar_c, 1.280));
  ok1(equals(basic.settings.polar_load, 36.0));
  ok1(equals(basic.settings.polar_reference_mass, 400.0));
  ok1(equals(basic.settings.polar_maximum_mass, 600.0));
  ok1(equals(basic.settings.polar_empty_weight, 325.0));
  ok1(equals(basic.settings.polar_pilot_weight, 70.0));

  /* Test with zero pilot weight */
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{3}};
  ok1(device->ParseNMEA("$PLXV0,POLAR,W,1.780,-3.030,1.930,30.0,292,600,265,0,LS 7,0*18", basic));

  ok1(basic.settings.polar_coefficients_available);
  ok1(basic.settings.polar_pilot_weight_available);
  ok1(equals(basic.settings.polar_pilot_weight, 0.0));

  delete device;
}

/**
 * LXNAV polar write regressions for #2397.
 *
 * PutPolar must emit LX-scaled coefficients and preserve device
 * metadata.  PutCrewMass must not fall back to a partial POLAR write
 * with empty a,b,c (that zeroes the polar on S-series varios).
 */
static void
TestLXV7PolarWrite()
{
  DumpPort dump;
  Device *device = lx_driver.CreateOnPort(dummy_config, dump);
  ok1(device != nullptr);

  LXDevice &lx = *static_cast<LXDevice *>(device);
  lx.ResetDeviceDetection();

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};

  /* Identify as S-series so PutPolar/PutCrewMass are active */
  ok1(device->ParseNMEA("$LXWP1,S8x,12345,1.0,1.0,12345*1D", basic));
  ok1(lx.IsSVario());

  dump.Clear();

  GlidePolar polar{0};
  const PolarCoefficients coeffs(0.0022032, -0.08784, 1.47);
  polar.SetCoefficients(coeffs, false);
  polar.SetReferenceMass(318, false);
  polar.SetEmptyMass(228, false);
  polar.SetCrewMass(90, false);
  polar.SetWingArea(9.8);
  polar.SetBugs(1);
  polar.SetBallastLitres(0);
  polar.SetVMax(75, false);
  polar.Update();
  ok1(polar.IsValid());

  NullOperationEnvironment env;

  /* Without cached metadata, PutPolar requests POLAR and does not
     write a destructive full sentence with max_weight=0. */
  ok1(device->PutPolar(polar, env));
  ok1(dump.FindContaining("PLXV0,POLAR,W,") == nullptr);
  ok1(dump.FindContaining("PLXV0,POLAR,R") != nullptr);

  /* Seed device_polar from a device POLAR response */
  dump.Clear();
  ok1(device->ParseNMEA(
        "$PLXV0,POLAR,W,1.780,-3.030,1.930,30.0,292,600,265,90,LS 7,0*21",
        basic));

  double a_lx, b_lx, c_lx;
  LXNAVPolar::ToNmeaPolar(coeffs, a_lx, b_lx, c_lx);
  const auto expected = fmt::format("PLXV0,POLAR,W,{:.6f},{:.6f},{:.6f},",
                                    a_lx, b_lx, c_lx);

  ok1(device->PutPolar(polar, env));
  const char *polar_line = dump.FindContaining("PLXV0,POLAR,W,");
  ok1(polar_line != nullptr);
  ok1(!LXNAVPolar::IsPartialPolarWrite(polar_line));
  ok1(strstr(polar_line, expected.c_str()) != nullptr);
  ok1(strstr(polar_line, ",600,") != nullptr);
  ok1(strstr(polar_line, ",LS 7,") != nullptr);

  /* After PutPolar, crew-mass updates must keep full coefficients */
  dump.Clear();
  ok1(device->PutCrewMass(95, env));
  const char *crew_line = dump.FindContaining("PLXV0,POLAR,W,");
  ok1(crew_line != nullptr);
  ok1(!LXNAVPolar::IsPartialPolarWrite(crew_line));
  ok1(strstr(crew_line, expected.c_str()) != nullptr);

  /* Receive-only path: cached POLAR enables full PutCrewMass without
     a prior PutPolar from XCSoar. */
  delete device;
  dump.Clear();
  device = lx_driver.CreateOnPort(dummy_config, dump);
  ok1(device != nullptr);
  LXDevice &lx2 = *static_cast<LXDevice *>(device);
  lx2.ResetDeviceDetection();
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{2}};
  ok1(device->ParseNMEA("$LXWP1,S8x,12345,1.0,1.0,12345*1D", basic));
  ok1(device->ParseNMEA(
        "$PLXV0,POLAR,W,1.780,-3.030,1.930,30.0,292,600,265,90,LS 7,0*21",
        basic));
  dump.Clear();

  ok1(device->PutCrewMass(95, env));
  const char *recv_crew = dump.FindContaining("PLXV0,POLAR,W,");
  ok1(recv_crew != nullptr);
  ok1(!LXNAVPolar::IsPartialPolarWrite(recv_crew));
  ok1(strstr(recv_crew, ",600,") != nullptr);
  ok1(strstr(recv_crew, ",95.0,") != nullptr ||
      strstr(recv_crew, ",95.00,") != nullptr ||
      strstr(recv_crew, ",95,") != nullptr);

  /* Fresh device: PutCrewMass without a cached polar must not emit
     a partial POLAR write that would zero a,b,c on the vario. */
  delete device;
  dump.Clear();
  device = lx_driver.CreateOnPort(dummy_config, dump);
  ok1(device != nullptr);
  LXDevice &lx3 = *static_cast<LXDevice *>(device);
  lx3.ResetDeviceDetection();
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{3}};
  ok1(device->ParseNMEA("$LXWP1,S8x,12345,1.0,1.0,12345*1D", basic));
  dump.Clear();

  ok1(device->PutCrewMass(95, env));

  bool any_partial = false;
  for (const auto &line : dump.GetLines())
    if (LXNAVPolar::IsPartialPolarWrite(line))
      any_partial = true;
  ok1(!any_partial);

  delete device;
}

/**
 * An empty-mass send before PLXV0 POLAR is cached must not be reported
 * as done, and the reply must not replace that mass (#3353).
 */
static void
TestLXEmptyMassBeforePolar()
{
  DumpPort dump;
  Device *device = lx_driver.CreateOnPort(dummy_config, dump);
  ok1(device != nullptr);

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$LXWP1,S8x,12345,1.0,1.0,12345*1D", basic));

  MoreData more;
  more.Reset();
  more.clock = basic.clock;
  DerivedInfo calculated{};
  /* Consume vario_just_detected so the flush below is not skipped. */
  device->OnCalculatedUpdate(more, calculated);

  NullOperationEnvironment env;
  dump.Clear();
  ok1(!device->PutEmptyMass(270, env));

  bool any_partial = false;
  bool any_full = false;
  for (const auto &line : dump.GetLines()) {
    if (LXNAVPolar::IsPartialPolarWrite(line))
      any_partial = true;
    if (line.find("POLAR,W,") != std::string::npos)
      any_full = true;
  }
  ok1(!any_partial);
  ok1(!any_full);
  ok1(dump.FindContaining("PLXV0,POLAR,R") != nullptr);

  basic.clock = TimeStamp{FloatDuration{2}};
  ok1(device->ParseNMEA(
        "$PLXV0,POLAR,W,1.780,-3.030,1.930,30.0,292,600,260,90,LS 7,0*24",
        basic));
  ok1(equals(basic.settings.polar_empty_weight, 270.));

  dump.Clear();
  more.clock = basic.clock;
  device->OnCalculatedUpdate(more, calculated);

  const char *written = dump.FindContaining("PLXV0,POLAR,W,");
  ok1(written != nullptr &&
      !LXNAVPolar::IsPartialPolarWrite(written));
  ok1(written != nullptr && strstr(written, ",270.0,") != nullptr);
  ok1(written != nullptr && strstr(written, "1.780000") != nullptr);
  ok1(written != nullptr && strstr(written, "LS 7") != nullptr);

  delete device;
}

/**
 * An MTOW send before PLXV0 POLAR is cached must not be reported as
 * done, and the reply must not replace that weight.
 */
static void
TestLXMaxTakeoffMassBeforePolar()
{
  DumpPort dump;
  Device *device = lx_driver.CreateOnPort(dummy_config, dump);
  ok1(device != nullptr);

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$LXWP1,S8x,12345,1.0,1.0,12345*1D", basic));

  MoreData more;
  more.Reset();
  more.clock = basic.clock;
  DerivedInfo calculated{};
  device->OnCalculatedUpdate(more, calculated);

  NullOperationEnvironment env;
  dump.Clear();
  ok1(device->PutMaxTakeoffMass(0, env));
  ok1(dump.GetLines().empty());

  ok1(!device->PutMaxTakeoffMass(550, env));

  bool any_partial = false;
  bool any_full = false;
  for (const auto &line : dump.GetLines()) {
    if (LXNAVPolar::IsPartialPolarWrite(line))
      any_partial = true;
    if (line.find("POLAR,W,") != std::string::npos)
      any_full = true;
  }
  ok1(!any_partial);
  ok1(!any_full);
  ok1(dump.FindContaining("PLXV0,POLAR,R") != nullptr);

  basic.clock = TimeStamp{FloatDuration{2}};
  ok1(device->ParseNMEA(
        "$PLXV0,POLAR,W,1.780,-3.030,1.930,30.0,292,600,260,90,LS 7,0*24",
        basic));
  ok1(equals(basic.settings.polar_maximum_mass, 550.));

  dump.Clear();
  more.clock = basic.clock;
  device->OnCalculatedUpdate(more, calculated);

  const char *written = dump.FindContaining("PLXV0,POLAR,W,");
  ok1(written != nullptr &&
      !LXNAVPolar::IsPartialPolarWrite(written));
  ok1(written != nullptr && strstr(written, ",550,") != nullptr);
  ok1(written != nullptr && strstr(written, ",260.0,") != nullptr);
  ok1(written != nullptr && strstr(written, "1.780000") != nullptr);

  delete device;
}

static void
TestLXRadioTransponder()
{
  NullPort null;
  Device *device = lx_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};

  /* Active frequency with station name */
  ok1(device->ParseNMEA("$PLXVC,RADIO,A,COMM,128800,CELJE*27", basic));
  ok1(basic.settings.has_active_frequency.IsValid());
  ok1(equals(basic.settings.active_frequency.GetKiloHertz(), 128800));
  ok1(basic.settings.active_freq_name.equals("CELJE"));

  /* Standby frequency without station name */
  ok1(device->ParseNMEA("$PLXVC,RADIO,A,SBY,121500*0E", basic));
  ok1(basic.settings.has_standby_frequency.IsValid());
  ok1(equals(basic.settings.standby_frequency.GetKiloHertz(), 121500));

  /* Active frequency without station name */
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{2}};
  ok1(device->ParseNMEA("$PLXVC,RADIO,A,COMM,118000*45", basic));
  ok1(basic.settings.has_active_frequency.IsValid());
  ok1(equals(basic.settings.active_frequency.GetKiloHertz(), 118000));

  /* Transponder squawk code (2000 display = 02000 octal = 1024 decimal) */
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{3}};
  ok1(device->ParseNMEA("$PLXVC,XPDR,A,SQUAWK,2000*06", basic));
  ok1(basic.settings.has_transponder_code.IsValid());
  ok1(equals(basic.settings.transponder_code.GetCode(),
             TransponderCode{02000}.GetCode()));

  /* Transponder mode ALT */
  ok1(device->ParseNMEA("$PLXVC,XPDR,A,MODE,ALT*54", basic));
  ok1(basic.settings.has_transponder_mode.IsValid());
  ok1(equals(basic.settings.transponder_mode.mode,
             TransponderMode::Mode::ALT));

  /* Emergency squawk (7700 display = 07700 octal = 4032 decimal) */
  ok1(device->ParseNMEA("$PLXVC,XPDR,A,SQUAWK,7700*04", basic));
  ok1(basic.settings.has_transponder_code.IsValid());
  ok1(equals(basic.settings.transponder_code.GetCode(),
             TransponderCode{07700}.GetCode()));

  /* Transponder mode SBY */
  ok1(device->ParseNMEA("$PLXVC,XPDR,A,MODE,SBY*45", basic));
  ok1(basic.settings.has_transponder_mode.IsValid());
  ok1(equals(basic.settings.transponder_mode.mode,
             TransponderMode::Mode::SBY));

  delete device;
}

static void
TestLXNavDeclare()
{
  /* Test coordinate formatting */

  /* Lat: 48 deg 46.667' N */
  {
    GeoPoint gp(Angle::Degrees(10.264717),
                Angle::Degrees(48.77778));
    const auto lat = LXNavDeclare::FormatLat(gp);
    ok1(lat.starts_with("4846."));
    ok1(lat.back() == 'N');

    const auto lon = LXNavDeclare::FormatLon(gp);
    ok1(lon.starts_with("01015."));
    ok1(lon.back() == 'E');
  }

  /* Southern / Western hemisphere */
  {
    GeoPoint gp(Angle::Degrees(-43.5), Angle::Degrees(-22.9));
    const auto lat = LXNavDeclare::FormatLat(gp);
    ok1(lat.back() == 'S');
    ok1(lat.starts_with("22"));

    const auto lon = LXNavDeclare::FormatLon(gp);
    ok1(lon.back() == 'W');
    ok1(lon.starts_with("043"));
  }

  /* Test OZ style mapping */
  ok1(LXNavDeclare::GetOZStyle(true, false) == 2);
  ok1(LXNavDeclare::GetOZStyle(false, false) == 1);
  ok1(LXNavDeclare::GetOZStyle(false, true) == 3);

  /* Test A12 bearing computation */
  {
    const GeoPoint start(Angle::Degrees(10.0), Angle::Degrees(48.0));
    const GeoPoint tp1(Angle::Degrees(10.0), Angle::Degrees(47.0));
    const GeoPoint tp2(Angle::Degrees(11.0), Angle::Degrees(47.0));
    const GeoPoint finish(Angle::Degrees(11.0), Angle::Degrees(48.0));

    /* Start -> next should be roughly 180 degrees (due south) */
    const Angle a12_start = LXNavDeclare::ComputeA12(
      start, start, tp1, true, false);
    ok1(a12_start.AsBearing().Degrees() > 170.0);
    ok1(a12_start.AsBearing().Degrees() < 190.0);

    /* Finish: bearing from finish toward prev */
    const Angle a12_finish = LXNavDeclare::ComputeA12(
      tp2, finish, finish, false, true);
    ok1(a12_finish.AsBearing().Degrees() > 170.0);
    ok1(a12_finish.AsBearing().Degrees() < 200.0);

    /* Intermediate: bisector of incoming and outgoing legs */
    const Angle a12_mid = LXNavDeclare::ComputeA12(
      start, tp1, tp2, false, false);
    ok1(a12_mid.AsBearing().Degrees() > 20.0);
    ok1(a12_mid.AsBearing().Degrees() < 70.0);
  }

  /* Test FormatOZLine with a cylinder start */
  {
    LoggerSettings logger_settings;
    logger_settings.pilot_name = "Test Pilot";
    Plane plane;
    plane.registration = "D-1234";
    plane.competition_id = "AB";
    plane.type = "ASW-27";

    Declaration decl(logger_settings, plane, nullptr);

    Waypoint wp_start(GeoPoint(Angle::Degrees(10.265),
                                Angle::Degrees(48.778)));
    wp_start.name = "START";
    wp_start.elevation = 585;
    wp_start.elevation_source = Waypoint::ElevationSource::FILE;

    Waypoint wp_tp1(GeoPoint(Angle::Degrees(9.702),
                              Angle::Degrees(47.192)));
    wp_tp1.name = "TP1";
    wp_tp1.elevation = 572;
    wp_tp1.elevation_source = Waypoint::ElevationSource::FILE;

    Waypoint wp_finish(GeoPoint(Angle::Degrees(11.552),
                                 Angle::Degrees(47.735)));
    wp_finish.name = "FINISH";
    wp_finish.elevation = 420;
    wp_finish.elevation_source = Waypoint::ElevationSource::FILE;

    decl.Append(wp_start);
    decl.Append(wp_tp1);
    decl.Append(wp_finish);

    ok1(decl.Size() == 3);

    /* Start OZ: index=-1, Style=2 (ozNext), cylinder */
    const auto oz0 = LXNavDeclare::FormatOZLine(decl, 0);
    ok1(oz0.starts_with("LLXVOZ=-1,"));
    ok1(oz0.find("Style=2") != std::string::npos);
    ok1(oz0.find("R1=1500m") != std::string::npos);
    ok1(oz0.find("A1=180.0") != std::string::npos);
    ok1(oz0.find("Near=0") != std::string::npos);
    ok1(oz0.find("Line=1") == std::string::npos);
    ok1(oz0.find("AAT=1") == std::string::npos);

    /* Intermediate OZ: index=0, Style=1 (ozSymmetric), cylinder */
    const auto oz1 = LXNavDeclare::FormatOZLine(decl, 1);
    ok1(oz1.starts_with("LLXVOZ=0,"));
    ok1(oz1.find("Style=1") != std::string::npos);
    ok1(oz1.find("R1=1500m") != std::string::npos);

    /* Finish OZ: index=1, Style=3 (ozPrev), Near=1 */
    const auto oz2 = LXNavDeclare::FormatOZLine(decl, 2);
    ok1(oz2.starts_with("LLXVOZ=1,"));
    ok1(oz2.find("Style=3") != std::string::npos);
    ok1(oz2.find("Near=1") != std::string::npos);

    ok1(oz0.find("Lat=") != std::string::npos);
    ok1(oz0.find("Lon=") != std::string::npos);
    ok1(oz1.find("Lat=") != std::string::npos);
    ok1(oz2.find("Lon=") != std::string::npos);
  }

  /* Test FormatOZLine with a LINE shape */
  {
    Declaration decl_line({}, Plane{}, nullptr);

    Waypoint wp1(GeoPoint(Angle::Degrees(10.0), Angle::Degrees(48.0)));
    wp1.name = "S";

    Waypoint wp2(GeoPoint(Angle::Degrees(11.0), Angle::Degrees(47.0)));
    wp2.name = "F";

    Declaration::TurnPoint tp1(wp1);
    tp1.shape = Declaration::TurnPoint::LINE;
    tp1.radius = 3000;
    tp1.sector_angle = Angle::QuarterCircle();
    decl_line.turnpoints.push_back(tp1);

    Declaration::TurnPoint tp2(wp2);
    tp2.shape = Declaration::TurnPoint::CYLINDER;
    tp2.radius = 500;
    decl_line.turnpoints.push_back(tp2);

    const auto oz_line = LXNavDeclare::FormatOZLine(decl_line, 0);
    ok1(oz_line.find("Line=1") != std::string::npos);
    ok1(oz_line.find("R1=3000m") != std::string::npos);
    ok1(oz_line.find("A1=45.0") != std::string::npos);
    ok1(oz_line.find("A2=0.0") != std::string::npos);

    const auto oz_cyl = LXNavDeclare::FormatOZLine(decl_line, 1);
    ok1(oz_cyl.find("Line=1") == std::string::npos);
    ok1(oz_cyl.find("R1=500m") != std::string::npos);
  }

  /* Test FormatOZLine with AAT point */
  {
    Declaration decl_aat({}, Plane{}, nullptr);
    decl_aat.is_aat_task = true;

    Waypoint wp1(GeoPoint(Angle::Degrees(10.0), Angle::Degrees(48.0)));
    wp1.name = "S";

    Waypoint wp2(GeoPoint(Angle::Degrees(11.0), Angle::Degrees(47.5)));
    wp2.name = "AAT1";

    Waypoint wp3(GeoPoint(Angle::Degrees(10.5), Angle::Degrees(48.0)));
    wp3.name = "F";

    Declaration::TurnPoint tp_s(wp1);
    decl_aat.turnpoints.push_back(tp_s);

    Declaration::TurnPoint tp_aat(wp2);
    tp_aat.shape = Declaration::TurnPoint::CYLINDER;
    tp_aat.radius = 5100;
    tp_aat.is_aat = true;
    decl_aat.turnpoints.push_back(tp_aat);

    Declaration::TurnPoint tp_f(wp3);
    tp_f.radius = 500;
    decl_aat.turnpoints.push_back(tp_f);

    const auto oz_aat = LXNavDeclare::FormatOZLine(decl_aat, 1);
    ok1(oz_aat.find("AAT=1") != std::string::npos);
    ok1(oz_aat.find("R1=5100m") != std::string::npos);
    ok1(oz_aat.starts_with("LLXVOZ=0,"));

    const auto oz_s = LXNavDeclare::FormatOZLine(decl_aat, 0);
    ok1(oz_s.find("AAT=1") == std::string::npos);

    const auto oz_f = LXNavDeclare::FormatOZLine(decl_aat, 2);
    ok1(oz_f.find("AAT=1") == std::string::npos);
  }

  /* Test FormatOZLine with keyhole (inner radius) */
  {
    Declaration decl_kh({}, Plane{}, nullptr);

    Waypoint wp1(GeoPoint(Angle::Degrees(10.0), Angle::Degrees(48.0)));
    wp1.name = "S";
    Waypoint wp2(GeoPoint(Angle::Degrees(11.0), Angle::Degrees(47.0)));
    wp2.name = "KH";
    Waypoint wp3(GeoPoint(Angle::Degrees(10.5), Angle::Degrees(48.0)));
    wp3.name = "F";

    decl_kh.turnpoints.push_back(Declaration::TurnPoint(wp1));

    Declaration::TurnPoint tp_kh(wp2);
    tp_kh.shape = Declaration::TurnPoint::DAEC_KEYHOLE;
    tp_kh.radius = 10000;
    tp_kh.sector_angle = Angle::QuarterCircle();
    tp_kh.inner_radius = 500;
    decl_kh.turnpoints.push_back(tp_kh);

    decl_kh.turnpoints.push_back(Declaration::TurnPoint(wp3));

    const auto oz_kh = LXNavDeclare::FormatOZLine(decl_kh, 1);
    ok1(oz_kh.find("R1=10000m") != std::string::npos);
    ok1(oz_kh.find("R2=500m") != std::string::npos);
    ok1(oz_kh.find("A2=180.0") != std::string::npos);
    ok1(oz_kh.find("A1=45.0") != std::string::npos);
  }

  /* Test C-record with elevation */
  {
    Waypoint wp(GeoPoint(Angle::Degrees(13.776),
                          Angle::Degrees(47.811)));
    wp.name = "EBENSEE";
    wp.elevation = 420;
    wp.elevation_source = Waypoint::ElevationSource::FILE;

    Declaration::TurnPoint tp(wp);
    const auto c_record = LXNavDeclare::FormatTurnPointCRecord(tp);

    ok1(c_record.starts_with("C"));
    ok1(c_record.find("EBENSEE") != std::string::npos);
    ok1(c_record.find("::420.00000") != std::string::npos);
  }

  /* Test C-record without elevation (defaults to 0) */
  {
    Waypoint wp(GeoPoint(Angle::Degrees(10.0),
                          Angle::Degrees(48.0)));
    wp.name = "NOELEVATION";

    Declaration::TurnPoint tp(wp);
    const auto c_record = LXNavDeclare::FormatTurnPointCRecord(tp);

    ok1(c_record.find("::0.00000") != std::string::npos);
  }
}

static void
TestILEC()
{
  NullPort null;
  Device *device = ilec_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* baro altitude disabled */
  ok1(device->ParseNMEA("$PILC,PDA1,1489,-3.21*69", nmea_info));
  ok1(!nmea_info.airspeed_available);
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -3.21));
  ok1(!nmea_info.external_wind_available);

  /* baro altitude enabled */
  ok1(device->ParseNMEA("$PILC,PDA1,1489,-3.21,274,15,58*7D", nmea_info));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 1489));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -3.21));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.norm, 15 / 3.6));
  ok1(equals(nmea_info.external_wind.bearing, 274));

  delete device;
}

static void
TestVega()
{
  NullPort null;
  Device *device = vega_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* enable FLARM mode (switches the $PGRMZ parser to pressure
     altitude) */
  NMEAParser parser;
  ok1(parser.ParseLine("$PFLAU,0,0,0,1,0,,0,,*63", nmea_info));
  ok1(parser.ParseLine("$PGRMZ,2447,F,2*0F", nmea_info));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 745.845));
  ok1(nmea_info.igc_pressure_altitude_available);
  ok1(equals(nmea_info.igc_pressure_altitude, nmea_info.pressure_altitude));

  ok1(device->ParseNMEA("$PDSWC,0,1002000,100,115*54", nmea_info));
  ok1(nmea_info.settings.mac_cready_available);
  ok1(equals(nmea_info.settings.mac_cready, 0));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 11.5));

  ok1(device->ParseNMEA("$PDVDV,1,0,1062,762,9252,0*5B", nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 0.1));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 0));
  ok1(equals(nmea_info.indicated_airspeed, 0));
  ok1(!nmea_info.static_pressure_available);
  ok1(!nmea_info.baro_altitude_available);
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 762));
  ok1(!nmea_info.igc_pressure_altitude_available);

  /* parse $PGRMZ again, it should be ignored */
  ok1(parser.ParseLine("$PGRMZ,2447,F,2*0F", nmea_info));
  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 762));
  ok1(!nmea_info.igc_pressure_altitude_available);

  delete device;
}

static void
TestOpenVario()
{
  NullPort null;
  Device *device = open_vario_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  // Empty sentence is handled by device driver
  ok1(device->ParseNMEA("$POV*49", nmea_info));

  // Checksums are validated
  ok1(!device->ParseNMEA("$POV*48", nmea_info));

  // TE vario is read
  ok1(device->ParseNMEA("$POV,E,2.15*14", nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 2.15));
  nmea_info.Reset();

  // uncomp vario is read
  ok1(device->ParseNMEA("$POV,e,2.15*34", nmea_info));
  ok1(nmea_info.noncomp_vario_available);
  ok1(equals(nmea_info.noncomp_vario, 2.15));
  nmea_info.Reset();

  // Static pressure is read
  ok1(device->ParseNMEA("$POV,P,1018.35*39", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetHectoPascal(), 1018.35));
  nmea_info.Reset();

  // Dynamic pressure is read
  ok1(device->ParseNMEA("$POV,Q,23.3*04", nmea_info));
  ok1(nmea_info.dyn_pressure_available);
  ok1(equals(nmea_info.dyn_pressure.GetPascal(), 23.3));
  nmea_info.Reset();

  // Total pressure is read
  ok1(device->ParseNMEA("$POV,R,1025.17*35", nmea_info));
  ok1(nmea_info.pitot_pressure_available);
  ok1(equals(nmea_info.pitot_pressure.GetHectoPascal(), 1025.17));
  nmea_info.Reset();

  // Multiple pressures are read
  ok1(device->ParseNMEA("$POV,P,1018.35,Q,23.3,R,1025.17*08", nmea_info));
  ok1(nmea_info.static_pressure_available);
  ok1(equals(nmea_info.static_pressure.GetHectoPascal(), 1018.35));
  ok1(nmea_info.dyn_pressure_available);
  ok1(equals(nmea_info.dyn_pressure.GetPascal(), 23.3));
  ok1(nmea_info.pitot_pressure_available);
  ok1(equals(nmea_info.pitot_pressure.GetHectoPascal(), 1025.17));
  nmea_info.Reset();

  // Airspeed is read
  ok1(device->ParseNMEA("$POV,S,123.45*05", nmea_info));
  ok1(nmea_info.airspeed_available);
  ok1(nmea_info.airspeed_real);
  ok1(equals(nmea_info.true_airspeed, 123.45 / 3.6));
  nmea_info.Reset();

  // Temperature is read
  ok1(device->ParseNMEA("$POV,T,23.52*35", nmea_info));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(),
             Temperature::FromCelsius(23.52).ToKelvin()));
  nmea_info.Reset();

  // Voltage is read
  ok1(device->ParseNMEA("$POV,V,11.99*31", nmea_info));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 11.99));
  nmea_info.Reset();

  // G-Load is read
  ok1(device->ParseNMEA("$POV,L,0.9134*14", nmea_info));
  ok1(nmea_info.acceleration.available);
  ok1(equals(nmea_info.acceleration.g_load, 0.9134));
  nmea_info.Reset();

  /* An A/a sample that is not published yet must not drop L. */
  ok1(device->ParseNMEA("$POV,L,0.9134*14", nmea_info));
  ok1(device->ParseNMEA("$POV,A,-1.5099,-.0292,13.7134*18", nmea_info));
  ok1(nmea_info.acceleration.available);
  ok1(equals(nmea_info.acceleration.g_load, 0.9134));
  nmea_info.Reset();

  // Acceleration is read, provide GLoad
  ok1(device->ParseNMEA("$POV,a,-1.5099,-.0292,13.7134*38", nmea_info));
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);
  // test mix of aligned and unaligned
  ok1(device->ParseNMEA("$POV,A,-1.5099,-.0292,13.7134*18", nmea_info));
  ok1(!nmea_info.acceleration.available);
  // needs 3 samples with same alignment
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);
  ok1(device->ParseNMEA("$POV,A,-1.5099,-.0292,13.7134*18", nmea_info));
  ok1(!nmea_info.acceleration.available);
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);
  ok1(device->ParseNMEA("$POV,A,-1.5099,-.0292,13.7134*18", nmea_info));
  ok1(nmea_info.acceleration.available);
  ok1(equals(nmea_info.acceleration.g_load * GRAVITY, SpaceDiagonal(-1.5099,-.0292,13.7134)));
  nmea_info.Reset();

  // Angular rate (aka gyroscope) is read
  ok1(device->ParseNMEA("$POV,G,4.165,-8.709,-10.479*1B", nmea_info));
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);
  ok1(device->ParseNMEA("$POV,G,4.165,-8.709,-10.479*1B", nmea_info));
  ok1(!nmea_info.gyroscope.available);
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);
  ok1(device->ParseNMEA("$POV,G,4.165,-8.709,-10.479*1B", nmea_info));
  ok1(nmea_info.gyroscope.available);
  ok1(nmea_info.gyroscope.real);
  ok1(nmea_info.gyroscope.fixed_and_aligned);
  ok1(equals(nmea_info.gyroscope.angular_rate_X, 4.165));
  ok1(equals(nmea_info.gyroscope.angular_rate_Y, -8.709));
  ok1(equals(nmea_info.gyroscope.angular_rate_Z, -10.479));
  nmea_info.Reset();

  // Angular rate, aligned and unaligned mixed
  ok1(device->ParseNMEA("$POV,G,4.165,-8.709,-10.479*1B", nmea_info));
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);
  ok1(device->ParseNMEA("$POV,g,4.165,-8.709,-10.479*3B", nmea_info));
  ok1(!nmea_info.gyroscope.available);
  nmea_info.Reset();

  // Angular rate from unaligned sensor
  ok1(device->ParseNMEA("$POV,g,4.165,-8.709,-10.479*3B", nmea_info));
  ok1(!nmea_info.gyroscope.available);
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);
  ok1(device->ParseNMEA("$POV,g,4.165,-8.709,-10.479*3B", nmea_info));
  ok1(nmea_info.gyroscope.available);
  ok1(nmea_info.gyroscope.real);
  ok1(!nmea_info.gyroscope.fixed_and_aligned);
  ok1(equals(nmea_info.gyroscope.angular_rate_X, 4.165));
  ok1(equals(nmea_info.gyroscope.angular_rate_Y, -8.709));
  ok1(equals(nmea_info.gyroscope.angular_rate_Z, -10.479));
  nmea_info.Reset();

  // Relative humidity is read
  ok1(device->ParseNMEA("$POV,H,58.42*24", nmea_info));
  ok1(nmea_info.humidity_available);
  ok1(equals(nmea_info.humidity, 58.42));

  delete device;
}

static void
TestWesterboer()
{
  NullPort null;
  Device *device = westerboer_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PWES0,20,-25,25,-22,2,-100,589,589,1260,1296,128,295*01",
                        nmea_info));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 589));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -2.5));
  ok1(nmea_info.netto_vario_available);
  ok1(equals(nmea_info.netto_vario, -2.2));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.indicated_airspeed, 35));
  ok1(equals(nmea_info.true_airspeed, 36));
  ok1(nmea_info.voltage_available);
  ok1(equals(nmea_info.voltage, 12.8));
  ok1(nmea_info.temperature_available);
  ok1(equals(nmea_info.temperature.ToKelvin(),
             Temperature::FromCelsius(29.5).ToKelvin()));

  ok1(device->ParseNMEA("$PWES1,20,21,0,030,1,6,385,10*1a", nmea_info));
  ok1(nmea_info.settings.mac_cready_available);
  ok1(equals(nmea_info.settings.mac_cready, 2.1));
  ok1(nmea_info.settings.wing_loading_available);
  ok1(equals(nmea_info.settings.wing_loading, 38.5));
  ok1(nmea_info.settings.bugs_available);
  ok1(equals(nmea_info.settings.bugs, 0.9));

  delete device;
}

static void
TestZander()
{
  NullPort null;
  Device *device = zander_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* baro altitude enabled */
  ok1(device->ParseNMEA("$PZAN1,02476,123456*04", nmea_info));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 2476));

  ok1(device->ParseNMEA("$PZAN2,123,9850*03", nmea_info));
  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.true_airspeed, 34.1667));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -1.5));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN3,+,026,V,321,035,A,321,035,V*44", nmea_info));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 321));
  ok1(equals(nmea_info.external_wind.norm, 9.72222));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN3,+,026,V,321,035,V,321,035,V*53", nmea_info));
  ok1(!nmea_info.external_wind_available);

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN3,+,026,A,321,035,A*2f", nmea_info));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 321));
  ok1(equals(nmea_info.external_wind.norm, 9.72222));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN3,+,026,A,321,035,A,V*55", nmea_info));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 321));
  ok1(equals(nmea_info.external_wind.norm, 9.72222));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN3,+,026,A,321,035,V,A*55", nmea_info));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 321));
  ok1(equals(nmea_info.external_wind.norm, 9.72222));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN3,+,026,A,321,035,A,A*42", nmea_info));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 321));
  ok1(equals(nmea_info.external_wind.norm, 9.72222));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN3,+,026,A,321,035,V*38", nmea_info));
  ok1(!nmea_info.external_wind_available);

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN3,+,026,A,321,035,V,V*42", nmea_info));
  ok1(!nmea_info.external_wind_available);

  ok1(device->ParseNMEA("$PZAN4,1.5,+,20,39,45*15", nmea_info));
  ok1(nmea_info.settings.mac_cready_available);
  ok1(equals(nmea_info.settings.mac_cready, 1.5));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN5,,MUEHL,123.4,KM,T,234*24", nmea_info));
  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::UNKNOWN);

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN5,SF,MUEHL,123.4,KM,T,234*31", nmea_info));
  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::CRUISE);

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PZAN5,VA,MUEHL,123.4,KM,T,234*33", nmea_info));
  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::CIRCLING);

  delete device;
}

static void
TestVaulter()
{
  NullPort null;
  Device *device = vaulter_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$PITV3,-16.0,-23.9,147.9,23.03,1.01*1C", nmea_info));
  ok1(nmea_info.attitude.bank_angle_available);
  ok1(equals(nmea_info.attitude.bank_angle, -16.0));
  ok1(nmea_info.attitude.pitch_angle_available);
  ok1(equals(nmea_info.attitude.pitch_angle, -23.9));
  ok1(nmea_info.attitude.heading_available);
  ok1(equals(nmea_info.attitude.heading, 147.9));

  ok1(nmea_info.airspeed_available);
  ok1(equals(nmea_info.indicated_airspeed, 23.03));

  ok1(nmea_info.acceleration.available);
  ok1(nmea_info.acceleration.real);
  ok1(equals(nmea_info.acceleration.g_load, 1.01));

  ok1(device->ParseNMEA("$PITV4,-0.04,0.57,-0.44,-102.0,-74.8,-73.7*3F", nmea_info));
  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -0.04));

  ok1(device->ParseNMEA("$PITV5,6.8,29.2,0.995,0.03,0,1.54*01", nmea_info));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 29.2));
  ok1(equals(nmea_info.external_wind.norm, 6.8));

  ok1(nmea_info.switch_state.flight_mode == SwitchState::FlightMode::CIRCLING);
  ok1(equals(nmea_info.settings.mac_cready, 1.54));

  delete device;
}

static void
TestXCTracer()
{
  NullPort null;
  Device *device = xctracer_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* empty sentence */
  ok1(device->ParseNMEA("$LXWP0,N,,,,,,,,,,,*6d", nmea_info));
  ok1(!nmea_info.pressure_altitude_available);
  ok1(!nmea_info.baro_altitude_available);
  ok1(!nmea_info.airspeed_available);
  ok1(!nmea_info.total_energy_vario_available);
  ok1(!nmea_info.external_wind_available);

  /* bad checksum */
  ok1(!device->ParseNMEA("$XCTRC*6d", nmea_info));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* altitude and !wind */
  ok1(device->ParseNMEA("$LXWP0,N,,1266.5,,,,,,,,248,23.1*55", nmea_info));
  ok1(nmea_info.pressure_altitude_available);
  ok1(!nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 1266.5));

  ok1(!nmea_info.airspeed_available);
  ok1(!nmea_info.total_energy_vario_available);
  ok1(!nmea_info.external_wind_available);

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* !airspeed and vario available */
  ok1(device->ParseNMEA("$LXWP0,Y,222.3,1665.5,1.71,,,,,,239,174,10.1*47",nmea_info));
  ok1(nmea_info.pressure_altitude_available);
  ok1(!nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.pressure_altitude,1665.5));
  ok1(!nmea_info.airspeed_available);

  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, 1.71));

  ok1(!nmea_info.external_wind_available);

  /* the XCTRC sentence */
  ok1(device->ParseNMEA("$XCTRC,2015,8,11,10,56,23,80,48.62825,8.104885,"
      "129.4,11.01,322.76,-5.05,,,,997.79,77*53",nmea_info));

  /* invalid date and time must be ignored */
  ok1(device->ParseNMEA("$XCTRC,3015,13,33*77",nmea_info));
  ok1(device->ParseNMEA("$XCTRC,,,,25,-1,99,33*69",nmea_info));

  /* now check the correct values */
  ok1(nmea_info.date_time_utc.year == 2015);
  ok1(nmea_info.date_time_utc.month == 8);
  ok1(nmea_info.date_time_utc.day == 11);
  ok1(nmea_info.date_time_utc.hour == 10);
  ok1(nmea_info.date_time_utc.minute == 56);
  ok1(nmea_info.date_time_utc.second == 23);
  ok1(equals(nmea_info.time, TimeStamp{FloatDuration{10 * 3600 + 56 * 60 + 23.80}}));

  ok1(nmea_info.location_available);
  ok1(equals(nmea_info.location.longitude, 8.104885));
  ok1(equals(nmea_info.location.latitude, 48.62825));

  ok1(nmea_info.gps_altitude_available);
  ok1(equals(nmea_info.gps_altitude, 129.4));

  ok1(nmea_info.ground_speed_available);
  ok1(equals(nmea_info.ground_speed, 11.01));

  ok1(nmea_info.track_available);
  ok1(equals(nmea_info.track,Angle::Degrees(322.76)));

  ok1(nmea_info.total_energy_vario_available);
  ok1(equals(nmea_info.total_energy_vario, -5.05));

  ok1(nmea_info.battery_level_available);
  ok1(equals(nmea_info.battery_level,77));

  delete device;
}

static void
TestACD()
{
  NullPort null;
  Device *device = acd_driver.CreateOnPort(dummy_config, null);
  ok1(device != NULL);

  NMEAInfo nmea_info;

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* test XPDR response */
  ok1(device->ParseNMEA("$PAAVS,XPDR,7000,1,0,1697,0,0*68",nmea_info));
  ok1(nmea_info.settings.has_transponder_code);
  ok1(nmea_info.settings.has_transponder_mode);
  ok1(equals(nmea_info.settings.transponder_code.GetCode(),
             TransponderCode{07000}.GetCode()));
  ok1(StringIsEqual(nmea_info.settings.transponder_mode.GetModeString(),
                    "ALT"));
  ok1(equals(nmea_info.settings.transponder_mode.mode, TransponderMode::Mode::ALT));

  ok1(device->ParseNMEA("$PAAVS,XPDR,7260,1,0,1762,1,0*66",nmea_info));
  ok1(equals(nmea_info.settings.transponder_mode.mode, TransponderMode::Mode::IDENT));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  ok1(!(device->ParseNMEA("$PAAVS,XPDR,9999,,,1697,,*6E",nmea_info)));
  ok1(!(nmea_info.settings.transponder_code.IsDefined()));
  ok1(!(nmea_info.settings.transponder_mode.IsDefined()));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* test ALT response */
  ok1(device->ParseNMEA("$PAAVS,ALT,526.23,457.33,100500*0E",
                        nmea_info));

  ok1(nmea_info.pressure_altitude_available);
  ok1(equals(nmea_info.pressure_altitude, 526.23));
  ok1(nmea_info.baro_altitude_available);
  ok1(equals(nmea_info.baro_altitude, 457.33));
  ok1(nmea_info.settings.qnh_available);
  ok1(equals(nmea_info.settings.qnh.GetPascal(), 100500));

  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};

  /* test COM response */
  ok1(device->ParseNMEA("$PAAVS,COM,130330,122500,100,75,1,1,0,0*0D",
                        nmea_info));

  ok1(nmea_info.settings.active_frequency.GetKiloHertz() == 130330);
  ok1(nmea_info.settings.standby_frequency.GetKiloHertz() == 122500);
  ok1(equals(nmea_info.settings.volume, 100));

  delete device;
}

class ACDConfigurationPort final : public Port {
  std::string request;
  std::string reply_body, followup_body;
  std::promise<void> request_complete;
  ACDDevice *device = nullptr;
  bool stopped = false;

public:
  ACDConfigurationPort(DataHandler &handler, std::string _reply_body,
                       std::string _followup_body = {})
    :Port(nullptr, handler), reply_body(std::move(_reply_body)),
     followup_body(std::move(_followup_body)) {}

  PortState GetState() const noexcept override { return PortState::READY; }
  std::size_t Write(std::span<const std::byte> src) override {
    request.append(reinterpret_cast<const char *>(src.data()), src.size());
    if (!request.empty() && request.back() == '\n') {
      request_complete.set_value();
      if (device == nullptr || reply_body.empty())
        return src.size();

      NMEAInfo info;
      info.Reset();
      info.clock = TimeStamp{FloatDuration{1}};
      const auto send_reply = [this, &info](const std::string &body) {
        const auto response = fmt::format("${}*{:02X}", body,
                                          NMEAChecksum(body));
        device->ParseNMEA(response.c_str(), info);
      };
      send_reply(reply_body);
      if (!followup_body.empty())
        send_reply(followup_body);
    }
    return src.size();
  }
  bool Drain() override { return true; }
  void Flush() override {}
  unsigned GetBaudrate() const noexcept override { return 9600; }
  void SetBaudrate(unsigned) override {}
  bool StopRxThread() override { stopped = true; return true; }
  bool StartRxThread() override { stopped = false; return true; }
  std::size_t Read(std::span<std::byte>) override { return 0; }
  void WaitRead(std::chrono::steady_clock::duration) override {}

  void SetDevice(ACDDevice &_device) noexcept { device = &_device; }
  void WaitForRequest() { request_complete.get_future().wait(); }
  const std::string &GetRequest() const noexcept { return request; }
  bool IsStopped() const noexcept { return stopped; }
};

static void
TestACDConfiguration()
{
  NullDataHandler handler;
  NullOperationEnvironment env;
  ACDConfigurationPort read_port(handler, "PAAVC,A,ACD,SWVER,46");
  ACDDevice read_device(read_port);
  read_port.SetDevice(read_device);
  std::string value;
  ok1(read_device.ReadConfiguration("ACD", "SWVER", value, env));
  ok1(value == "46");
  ok1(read_port.GetRequest().starts_with("$PAAVC,R,ACD,SWVER*"));
  ok1(!read_port.IsStopped());

  ACDConfigurationPort delayed_port(handler, "");
  ACDDevice delayed_device(delayed_port);
  delayed_port.SetDevice(delayed_device);
  std::string delayed_value;
  bool delayed_ok = false;
  std::jthread requester([&] {
    delayed_ok = delayed_device.ReadConfiguration("ACD", "SWVER",
                                                  delayed_value, env);
  });
  delayed_port.WaitForRequest();
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  NMEAInfo delayed_info;
  delayed_info.Reset();
  delayed_info.clock = TimeStamp{FloatDuration{1}};
  ok1(delayed_device.ParseNMEA("$PAAVC,A,ACD,SWVER,46*05", delayed_info));
  requester.join();
  ok1(delayed_ok && delayed_value == "46");

  ACDConfigurationPort write_port(handler, "PAAVC,A,COMM,RXVOL1,75");
  ACDDevice write_device(write_port);
  write_port.SetDevice(write_device);
  ok1(write_device.WriteConfiguration("COMM", "RXVOL1", 75, env));
  ok1(write_port.GetRequest().starts_with(
        "$PAAVC,S,COMM,RXVOL1,75*"));

  ACDConfigurationPort error_port(handler, "PAAVC,A,COMM,ERROR",
                                  "PAAVC,A,COMM,SQL,45");
  ACDDevice error_device(error_port);
  error_port.SetDevice(error_device);
  ok1(!error_device.ReadConfiguration("COMM", "SQL", value, env));

  ACDConfigurationPort generic_error_port(handler, "PAAVC,A,ERROR",
                                          "PAAVC,A,COMM,SQL,45");
  ACDDevice generic_error_device(generic_error_port);
  generic_error_port.SetDevice(generic_error_device);
  ok1(!generic_error_device.ReadConfiguration("COMM", "SQL", value, env));

  unsigned number = 0;
  ACDConfigurationPort numeric_port(handler, "PAAVC,A,COMM,RXVOL1,75");
  ACDDevice numeric_device(numeric_port);
  numeric_port.SetDevice(numeric_device);
  ok1(numeric_device.ReadConfigurationUnsigned(
    "COMM", "RXVOL1", number, 100, env));
  ok1(number == 75);

  ACDConfigurationPort invalid_port(handler, "PAAVC,A,COMM,RXVOL1,75x");
  ACDDevice invalid_device(invalid_port);
  invalid_port.SetDevice(invalid_device);
  ok1(!invalid_device.ReadConfigurationUnsigned(
    "COMM", "RXVOL1", number, 100, env));
  ok1(number == 75);

  ACDConfigurationPort range_port(handler, "PAAVC,A,COMM,RXVOL1,101");
  ACDDevice range_device(range_port);
  range_port.SetDevice(range_device);
  ok1(!range_device.ReadConfigurationUnsigned(
    "COMM", "RXVOL1", number, 100, env));
}

static void
TestDeclare(const struct DeviceRegister &driver)
{
  NullDataHandler handler;
  FaultInjectionPort port(nullptr, handler);
  Device *device = driver.CreateOnPort(dummy_config, port);
  ok1(device != NULL);

  LoggerSettings logger_settings;
  logger_settings.pilot_name = "Foo Bar";
  Plane plane;
  plane.registration = "D-3003";
  plane.competition_id = "33";
  plane.type = "Cirrus";

  Declaration declaration(logger_settings, plane, NULL);
  const GeoPoint gp(Angle::Degrees(7.7061111111111114),
                    Angle::Degrees(51.051944444444445));
  Waypoint wp(gp);
  wp.name = "Foo";
  wp.elevation = 123;
  wp.elevation_source = Waypoint::ElevationSource::FILE;
  declaration.Append(wp);
  declaration.Append(wp);
  declaration.Append(wp);
  declaration.Append(wp);

  NullOperationEnvironment env;

  for (unsigned i = 0; i < 1024; ++i) {
    inject_port_fault = i;
    bool success;
    try {
      success = device->Declare(declaration, NULL, env);
    } catch (...) {
      success = false;
    }
    if (success || !port.running ||
        port.baud_rate != FaultInjectionPort::DEFAULT_BAUD_RATE)
      break;
  }

  try {
    device->EnableNMEA(env);
  } catch (...) {
  }

  ok1(port.baud_rate == FaultInjectionPort::DEFAULT_BAUD_RATE);

  delete device;
}

static void
TestFlightList(const struct DeviceRegister &driver)
{
  NullDataHandler handler;
  FaultInjectionPort port(nullptr, handler);
  Device *device = driver.CreateOnPort(dummy_config, port);
  ok1(device != NULL);

  NullOperationEnvironment env;

  for (unsigned i = 0; i < 1024; ++i) {
    inject_port_fault = i;
    RecordedFlightList flight_list;
    bool success;
    try {
      success = device->ReadFlightList(flight_list, env);
    } catch (...) {
      success = false;
    }
    if (success || !port.running ||
        port.baud_rate != FaultInjectionPort::DEFAULT_BAUD_RATE)
      break;
  }

  try {
    device->EnableNMEA(env);
  } catch (...) {
  }

  ok1(port.baud_rate == FaultInjectionPort::DEFAULT_BAUD_RATE);

  delete device;
}

/**
 * Test that NMEAParser::ReadTime() preserves sub-second precision
 * from the NMEA time field (HHMMSS.SS).
 *
 * Before the fix, ReadTime() routed through BrokenTime which only
 * stores integer seconds, losing the fractional part.
 * See: https://github.com/XCSoar/XCSoar/issues/2207
 */
static void
TestSubSecondPrecision()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);

  /* parse a GPRMC sentence with .50 fractional seconds */
  ok1(parser.ParseLine("$GPRMC,082310.50,A,5103.5403,N,00741.5742,E,055.3,022.4,230610,000.3,W*46",
                        nmea_info));

  /* the integer part must be correct */
  ok1(nmea_info.date_time_utc.hour == 8);
  ok1(nmea_info.date_time_utc.minute == 23);
  ok1(nmea_info.date_time_utc.second == 10);

  /* the sub-second part must be preserved in info.time */
  ok1(equals(nmea_info.time, TimeStamp{FloatDuration{8 * 3600 + 23 * 60 + 10.50}}));
  const auto time_50 = nmea_info.time;

  /* parse a second fix at .00 of the next second */
  nmea_info.clock = TimeStamp{FloatDuration{2}};
  ok1(parser.ParseLine("$GPRMC,082311.00,A,5103.5403,N,00741.5742,E,055.3,022.4,230610,000.3,W*42",
                        nmea_info));

  ok1(equals(nmea_info.time, TimeStamp{FloatDuration{8 * 3600 + 23 * 60 + 11.00}}));

  /* the difference between the two fixes must be exactly 0.50 seconds,
     not 1.0 seconds (which would indicate truncation to integer seconds) */
  const double delta = (nmea_info.time - time_50).count();
  ok1(fabs(delta - 0.50) < 0.01);
}

/**
 * Test that the MWV parser checks the status field (field 5).
 * Status 'V' means data invalid and should be rejected.
 */
static void
TestMWVStatus()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);

  /* MWV with status A (valid) — must be accepted */
  ok1(parser.ParseLine("$WIMWV,12.1,T,10.1,M,A*24", nmea_info));
  ok1(nmea_info.external_wind_available);

  /* MWV with status V (invalid) — must drop the previous wind */
  ok1(parser.ParseLine("$WIMWV,12.1,T,10.1,M,V*33", nmea_info));
  ok1(!nmea_info.external_wind_available);
}

/**
 * Test that the MWV parser distinguishes between Relative (R) and
 * True (T) wind reference.  Relative wind (referenced to vessel heading)
 * should not be stored as true wind bearing.
 */
static void
TestMWVRelativeTrue()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);

  /* MWV with True reference — must be accepted */
  ok1(parser.ParseLine("$WIMWV,45.0,T,10.1,M,A*27", nmea_info));
  ok1(nmea_info.external_wind_available);
  ok1(equals(nmea_info.external_wind.bearing, 45.0));

  /* clear the wind */
  nmea_info.external_wind_available.Clear();

  /* MWV with Relative reference — must be rejected (or handled differently)
     since XCSoar's external_wind expects a true bearing */
  ok1(parser.ParseLine("$WIMWV,45.0,R,10.1,M,A*21", nmea_info));
  ok1(!nmea_info.external_wind_available);
}

/**
 * Static pressure and pressure altitude are one ambient-pressure
 * source.  A later device must not fill the other form (#3268).
 */
static void
TestAmbientPressureComplement()
{
  const auto clock = TimeStamp{FloatDuration{1}};

  NMEAInfo higher, lower;
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);

  /* Pressure altitude on the earlier device blocks static pressure. */
  higher.ProvidePressureAltitude(262.1);
  lower.ProvideStaticPressure(AtmosphericPressure::HectoPascal(980));
  higher.Complement(lower);
  ok1(higher.pressure_altitude_available);
  ok1(equals(higher.pressure_altitude, 262.1));
  ok1(!higher.static_pressure_available);

  /* Static pressure on the earlier device blocks pressure altitude. */
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);
  higher.ProvideStaticPressure(AtmosphericPressure::HectoPascal(980));
  lower.ProvidePressureAltitude(100);
  higher.Complement(lower);
  ok1(higher.static_pressure_available);
  ok1(equals(higher.static_pressure.GetHectoPascal(), 980));
  ok1(!higher.pressure_altitude_available);

  /* The first device to supply pressure keeps both of its forms. */
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);
  lower.ProvideStaticPressure(AtmosphericPressure::HectoPascal(990));
  lower.ProvidePressureAltitude(150);
  higher.Complement(lower);
  ok1(higher.static_pressure_available);
  ok1(equals(higher.static_pressure.GetHectoPascal(), 990));
  ok1(higher.pressure_altitude_available);
  ok1(equals(higher.pressure_altitude, 150));

  /* Pitot that belongs to the rejected static pressure stays behind. */
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);
  higher.ProvidePressureAltitude(200);
  lower.ProvideStaticPressure(AtmosphericPressure::HectoPascal(970));
  lower.ProvidePitotPressure(AtmosphericPressure::HectoPascal(972));
  higher.Complement(lower);
  ok1(higher.pressure_altitude_available);
  ok1(!higher.static_pressure_available);
  ok1(!higher.pitot_pressure_available);

  /* Pitot without a static pressure still fills in. */
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);
  higher.ProvidePressureAltitude(200);
  lower.ProvidePitotPressure(AtmosphericPressure::HectoPascal(972));
  higher.Complement(lower);
  ok1(higher.pitot_pressure_available);
  ok1(equals(higher.pitot_pressure.GetHectoPascal(), 972));

  /* No earlier pressure: the later static pressure is used. */
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);
  lower.ProvideStaticPressure(AtmosphericPressure::HectoPascal(985));
  higher.Complement(lower);
  ok1(higher.static_pressure_available);
  ok1(equals(higher.static_pressure.GetHectoPascal(), 985));
  ok1(!higher.pressure_altitude_available);
}

/**
 * Uncompensated, total-energy and netto vario are one climb rate.
 * A later device must not fill another form.
 */
static void
TestVarioComplement()
{
  const auto clock = TimeStamp{FloatDuration{1}};

  NMEAInfo higher, lower;
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);

  /* Total-energy vario blocks a later uncompensated vario. */
  higher.ProvideTotalEnergyVario(1.5);
  lower.ProvideNoncompVario(0.2);
  higher.Complement(lower);
  ok1(higher.total_energy_vario_available);
  ok1(equals(higher.total_energy_vario, 1.5));
  ok1(!higher.noncomp_vario_available);

  /* Uncompensated vario blocks a later total-energy vario. */
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);
  higher.ProvideNoncompVario(0.4);
  lower.ProvideTotalEnergyVario(2.0);
  higher.Complement(lower);
  ok1(higher.noncomp_vario_available);
  ok1(equals(higher.noncomp_vario, 0.4));
  ok1(!higher.total_energy_vario_available);

  /* The first device to supply a vario keeps both of its forms. */
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);
  lower.ProvideTotalEnergyVario(1.2);
  lower.ProvideNoncompVario(0.8);
  higher.Complement(lower);
  ok1(higher.total_energy_vario_available);
  ok1(equals(higher.total_energy_vario, 1.2));
  ok1(higher.noncomp_vario_available);
  ok1(equals(higher.noncomp_vario, 0.8));

  /* Total-energy vario blocks a later netto vario. */
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);
  higher.ProvideTotalEnergyVario(1.1);
  lower.ProvideNettoVario(0.3);
  higher.Complement(lower);
  ok1(higher.total_energy_vario_available);
  ok1(equals(higher.total_energy_vario, 1.1));
  ok1(!higher.netto_vario_available);

  /* No earlier vario: the later uncompensated value is used. */
  higher.Reset();
  lower.Reset();
  higher.clock = clock;
  lower.clock = clock;
  lower.alive.Update(clock);
  lower.ProvideNoncompVario(-0.5);
  higher.Complement(lower);
  ok1(higher.noncomp_vario_available);
  ok1(equals(higher.noncomp_vario, -0.5));
  ok1(!higher.total_energy_vario_available);
}

/**
 * Test that NMEAInfo::Complement() correctly copies stall_ratio AND
 * updates stall_ratio_available.
 */
static void
TestStallRatioComplement()
{
  NMEAInfo a, b;
  a.Reset();
  b.Reset();

  a.clock = TimeStamp{FloatDuration{1}};
  b.clock = TimeStamp{FloatDuration{1}};

  /* 'a' has no stall ratio */
  ok1(!a.stall_ratio_available);

  /* 'b' provides a stall ratio */
  b.stall_ratio = 0.75;
  b.stall_ratio_available.Update(b.clock);
  b.alive.Update(b.clock);
  ok1(b.stall_ratio_available);

  /* Complement 'a' with 'b' — both value and flag must be copied */
  a.Complement(b);
  ok1(a.stall_ratio_available);
  ok1(equals(a.stall_ratio, 0.75));
}

/**
 * Test that temperature_available and humidity_available are now
 * Validity objects that properly expire.
 */
static void
TestTemperatureHumidityValidity()
{
  NMEAInfo info;
  info.Reset();
  info.clock = TimeStamp{FloatDuration{1}};

  /* initially not valid */
  ok1(!info.temperature_available);
  ok1(!info.humidity_available);

  /* after Update(), they become valid */
  info.temperature = Temperature::FromCelsius(20);
  info.temperature_available.Update(info.clock);
  info.humidity = 50;
  info.humidity_available.Update(info.clock);
  ok1(info.temperature_available);
  ok1(info.humidity_available);

  /* advance clock well past the 30s expiry timeout */
  info.clock = TimeStamp{FloatDuration{60}};
  info.Expire();
  ok1(!info.temperature_available);
  ok1(!info.humidity_available);

  /* Test Complement: temperature/humidity from second source should be
     adopted when primary has none */
  NMEAInfo a, b;
  a.Reset();
  b.Reset();
  a.clock = TimeStamp{FloatDuration{1}};
  b.clock = TimeStamp{FloatDuration{1}};

  b.alive.Update(b.clock);
  b.temperature = Temperature::FromCelsius(25);
  b.temperature_available.Update(b.clock);
  b.humidity = 65;
  b.humidity_available.Update(b.clock);

  ok1(!a.temperature_available);
  ok1(!a.humidity_available);
  a.Complement(b);
  ok1(a.temperature_available);
  ok1(equals(a.temperature.ToCelsius(), 25));
  ok1(a.humidity_available);
  ok1(equals(a.humidity, 65));
}

/**
 * GGA MSL + geoid separation fills ellipsoid altitude; missing
 * geoid treats GGA altitude as ellipsoid; empty altitude clears
 * ellipsoid Validity.
 */
static void
TestGGAEllipsoidAltitude()
{
  NMEAParser parser;
  NMEAInfo info;
  info.Reset();
  info.clock = TimeStamp{FloatDuration{1}};
  info.alive.Update(info.clock);

  ok1(parser.ParseLine("$GPRMC,152144.00,A,4537.06717,N,07438.94746,W,000.0,000.0,051024,000.0,W*5F",
                        info));

  /* Issue #1605: MSL 47.4 m, geoid -33.4 m → ellipsoid 14 m */
  ok1(parser.ParseLine("$GPGGA,152145.00,4537.06717,N,07438.94746,W,1,07,1.25,47.4,M,-33.4,M,,*55",
                        info));
  ok1(info.gps_altitude_available);
  ok1(equals(info.gps_altitude, 47.4));
  ok1(info.gps_ellipsoid_altitude_available);
  ok1(equals(info.gps_ellipsoid_altitude, 14.0));

  /* Missing geoid: GGA altitude is treated as ellipsoid height */
  ok1(parser.ParseLine("$GPGGA,152146.00,4537.06717,N,07438.94746,W,1,07,1.25,100.0,M,,M,,*57",
                        info));
  ok1(info.gps_ellipsoid_altitude_available);
  ok1(equals(info.gps_ellipsoid_altitude, 100.0));
  ok1(equals(info.gps_altitude, 100.0));

  /* Empty altitude clears both AMSL and ellipsoid Validity */
  ok1(parser.ParseLine("$GPGGA,152147.00,4537.06717,N,07438.94746,W,1,07,1.25,,M,,M,,*79",
                        info));
  ok1(!info.gps_altitude_available);
  ok1(!info.gps_ellipsoid_altitude_available);
}

/**
 * gps_ellipsoid_altitude_available must use Validity: a real zero
 * complements, AMSL-only sources must not clobber ellipsoid, and
 * the flag expires.
 */
static void
TestEllipsoidAltitudeValidity()
{
  NMEAInfo a, b;
  a.Reset();
  b.Reset();
  a.clock = TimeStamp{FloatDuration{1}};
  b.clock = TimeStamp{FloatDuration{1}};
  b.alive.Update(b.clock);

  b.gps_ellipsoid_altitude = 0;
  b.gps_ellipsoid_altitude_available.Update(b.clock);
  ok1(!a.gps_ellipsoid_altitude_available);
  a.Complement(b);
  ok1(a.gps_ellipsoid_altitude_available);
  ok1(equals(a.gps_ellipsoid_altitude, 0));

  NMEAInfo c, d;
  c.Reset();
  d.Reset();
  c.clock = TimeStamp{FloatDuration{1}};
  d.clock = TimeStamp{FloatDuration{1}};
  c.gps_ellipsoid_altitude = 42;
  c.gps_ellipsoid_altitude_available.Update(c.clock);
  d.alive.Update(d.clock);
  d.gps_altitude = 100;
  d.gps_altitude_available.Update(d.clock);
  c.Complement(d);
  ok1(c.gps_ellipsoid_altitude_available);
  ok1(equals(c.gps_ellipsoid_altitude, 42));
  ok1(c.gps_altitude_available);
  ok1(equals(c.gps_altitude, 100));

  NMEAInfo e;
  e.Reset();
  e.clock = TimeStamp{FloatDuration{1}};
  e.gps_ellipsoid_altitude = 14;
  e.gps_ellipsoid_altitude_available.Update(e.clock);
  ok1(e.gps_ellipsoid_altitude_available);
  e.clock = TimeStamp{FloatDuration{60}};
  e.Expire();
  ok1(!e.gps_ellipsoid_altitude_available);
}

/**
 * Test that ReadGeoAngle handles NMEA fields without a decimal point
 * gracefully (no crash or undefined behavior).
 */
static void
TestReadGeoAngleNoDot()
{
  NMEAParser parser;
  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);

  /* A malformed GGA with latitude/longitude missing decimal points
     should not crash.  GGA does not update location (that's RMC's job),
     but ReadGeoPoint must handle the missing dots without UB. */
  ok1(parser.ParseLine("$GPGGA,120000,12345,N,12345,E,1,04,1.0,100.0,M,0.0,M,,*45", nmea_info));
  ok1(!nmea_info.location_available);
}

/**
 * Test the GLL (Geographic Position - Latitude/Longitude) parser.
 */
static void
TestGLL()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);

  /* first, advance time with an RMC so TimeHasAdvanced works */
  ok1(parser.ParseLine("$GPRMC,082309.00,A,5103.5403,N,00741.5742,E,055.3,022.4,230610,000.3,W*4B",
                        nmea_info));

  /* GLL with valid status — should update location */
  ok1(parser.ParseLine("$GPGLL,5103.5403,N,00741.5742,E,082311.00,A*0E",
                        nmea_info));
  ok1(nmea_info.location_available);
  ok1(equals(nmea_info.location.latitude, 51.059));
  ok1(equals(nmea_info.location.longitude, 7.693));
  ok1(nmea_info.date_time_utc.hour == 8);
  ok1(nmea_info.date_time_utc.minute == 23);
  ok1(nmea_info.date_time_utc.second == 11);
  ok1(nmea_info.gps.real);

  /* GLL with invalid status V — should clear location_available */
  ok1(parser.ParseLine("$GPGLL,5103.5403,N,00741.5742,E,082314.00,V*1C",
                        nmea_info));
  ok1(!nmea_info.location_available);

  /* GLL with valid status again — location restored */
  ok1(parser.ParseLine("$GPGLL,5103.5403,N,00741.5742,E,082317.00,A*08",
                        nmea_info));
  ok1(nmea_info.location_available);
}

/**
 * Test the GSA (GPS DOP and Active Satellites) parser.
 */
static void
TestGSA()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);

  /* advance time first */
  ok1(parser.ParseLine("$GPRMC,082318.00,A,5103.5403,N,00741.5742,E,055.3,022.4,230610,000.3,W*4B",
                        nmea_info));

  /* GSA with 3D fix, 12 satellites, and DOP values */
  ok1(parser.ParseLine("$GPGSA,A,3,01,02,03,04,05,06,07,08,09,10,11,12,1.2,0.8,0.9*33",
                        nmea_info));
  ok1(nmea_info.gps.satellite_ids_available);
  ok1(nmea_info.gps.satellite_ids[0] == 1);
  ok1(nmea_info.gps.satellite_ids[5] == 6);
  ok1(nmea_info.gps.satellite_ids[11] == 12);
  ok1(equals(nmea_info.gps.pdop, 1.2));
  ok1(equals(nmea_info.gps.hdop, 0.8));
  ok1(equals(nmea_info.gps.vdop, 0.9));

  /* GSA with no fix (mode 1) — should clear location_available */
  nmea_info.location_available.Update(nmea_info.clock);
  ok1(nmea_info.location_available);
  ok1(parser.ParseLine("$GPGSA,A,1,,,,,,,,,,,,99.9,99.9,99.9*25",
                        nmea_info));
  ok1(!nmea_info.location_available);

  /* GSA with 2D fix and partial satellites */
  ok1(parser.ParseLine("$GPGSA,M,2,01,02,03,,,,,,,,,,2.5,1.3,2.1*39",
                        nmea_info));
  ok1(nmea_info.gps.satellite_ids[0] == 1);
  ok1(nmea_info.gps.satellite_ids[1] == 2);
  ok1(nmea_info.gps.satellite_ids[2] == 3);
  ok1(nmea_info.gps.satellite_ids[3] == 0);
  ok1(equals(nmea_info.gps.pdop, 2.5));
  ok1(equals(nmea_info.gps.hdop, 1.3));
  ok1(equals(nmea_info.gps.vdop, 2.1));
}

/**
 * Test parser robustness with malformed, truncated, and edge-case
 * NMEA sentences.
 */
static void
TestMalformedInput()
{
  NMEAParser parser;

  NMEAInfo nmea_info;
  nmea_info.Reset();
  nmea_info.clock = TimeStamp{FloatDuration{1}};
  nmea_info.alive.Update(nmea_info.clock);

  /* sentences that don't start with $ are rejected */
  ok1(!parser.ParseLine("GPRMC,082310,A,5103.5403,N,00741.5742,E,055.3,022.4,230610,000.3,W*6C",
                         nmea_info));

  /* empty string */
  ok1(!parser.ParseLine("", nmea_info));

  /* just a dollar sign */
  ok1(!parser.ParseLine("$", nmea_info));

  /* too short sentence type (less than 6 chars) */
  ok1(!parser.ParseLine("$GP*00", nmea_info));

  /* bad checksum — should be rejected */
  ok1(!parser.ParseLine("$HCHDM,182.7,M*26", nmea_info));

  /* missing checksum entirely — ParseLine should reject */
  ok1(!parser.ParseLine("$GPRMC,082321.00,A,5103.5403,N", nmea_info));

  /* RMC with all empty fields (except V status) */
  ok1(parser.ParseLine("$GPRMC,,V,,,,,,,,,*31", nmea_info));
  ok1(!nmea_info.location_available);

  /* advance time so subsequent sentences can be parsed */
  ok1(parser.ParseLine("$GPRMC,082322.00,A,5103.5403,N,00741.5742,E,055.3,022.4,230610,000.3,W*42",
                        nmea_info));
  ok1(nmea_info.location_available);

  /* GGA with fix quality 0 (no fix) and empty position */
  ok1(parser.ParseLine("$GPGGA,082323.00,,,,,0,00,,,M,,M,,*40",
                        nmea_info));

  /* GGA with extreme altitude — should still parse */
  ok1(parser.ParseLine("$GPGGA,082324.00,5103.5403,N,00741.5742,E,1,04,1.0,99999.0,M,47.0,M,,*6F",
                        nmea_info));
  ok1(nmea_info.gps_altitude_available);
  ok1(equals(nmea_info.gps_altitude, 99999.0));

  /* RMC with extreme ground speed — should parse without crash */
  ok1(parser.ParseLine("$GPRMC,082325.00,A,5103.5403,N,00741.5742,E,99999.9,022.4,230610,000.3,W*46",
                        nmea_info));
  ok1(nmea_info.ground_speed_available);

  /* RMC with V status — location should be cleared */
  ok1(parser.ParseLine("$GPRMC,082326.00,V,,,,,,,230610,,*14",
                        nmea_info));
  ok1(!nmea_info.location_available);

  /* MWV with missing wind speed — should not crash */
  ok1(!parser.ParseLine("$WIMWV,12.1,T,,M,A*3A", nmea_info));

  /* MWV with missing bearing — should not crash */
  ok1(!parser.ParseLine("$WIMWV,,T,10.1,M,A*38", nmea_info));

  /* HDM with empty heading — should not crash, clears heading */
  ok1(parser.ParseLine("$HCHDM,,M*07", nmea_info));
  ok1(!nmea_info.attitude.heading_available);

  /* GSA with completely empty fields — should not crash */
  ok1(parser.ParseLine("$GPGSA,,,,,,,,,,,,,,,,,*6E", nmea_info));
}

static void
TestFlarmTrafficBuilder()
{
  ok1(SkyLinesTracking::FlarmTrafficBuilder::ResolveId(0x80123456u,
       FlarmId::Undefined()) == FlarmId::FromValue(0x123456u));

  const FlarmId defined = FlarmId::FromValue(0xABCDEFu);
  ok1(SkyLinesTracking::FlarmTrafficBuilder::ResolveId(0x123u, defined) ==
      defined);

  ok1(SkyLinesTracking::FlarmTrafficBuilder::SourceForOnline(
        42u, SkyLinesTracking::TrafficSource::CLOUD) ==
      FlarmTraffic::SourceType::CLOUD);
  ok1(SkyLinesTracking::FlarmTrafficBuilder::SourceForOnline(
        0x80000001u, SkyLinesTracking::TrafficSource::CLOUD) ==
      FlarmTraffic::SourceType::OGN);
  ok1(SkyLinesTracking::FlarmTrafficBuilder::SourceForOnline(
        1u, SkyLinesTracking::TrafficSource::SKYLINES) ==
      FlarmTraffic::SourceType::SKYLINES);

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  basic.location = GeoPoint(Angle::Degrees(51), Angle::Degrees(7));
  basic.location_available.Update(basic.clock);
  basic.gps_altitude = 1000;
  basic.gps_altitude_available.Update(basic.clock);

  FlarmTraffic traffic = SkyLinesTracking::FlarmTrafficBuilder::Build(
    0x80000001u, GeoPoint(Angle::Degrees(51.01), Angle::Degrees(7.01)),
    1200, true, SkyLinesTracking::TrafficSource::CLOUD,
    90, true, FlarmId::Undefined(), 1, nullptr);

  ok1(traffic.source == FlarmTraffic::SourceType::OGN);
  ok1(traffic.absolute_location);
  ok1(traffic.absolute_altitude);
  ok1(SkyLinesTracking::FlarmTrafficBuilder::FillRelative(traffic, basic));
  ok1(traffic.relative_east != 0 || traffic.relative_north != 0);
  ok1(equals(double(traffic.relative_altitude), 200));

  basic.pressure_altitude = 950;
  basic.pressure_altitude_available.Update(basic.clock);
  ok1(SkyLinesTracking::FlarmTrafficBuilder::FillRelative(traffic, basic));
  ok1(equals(double(traffic.relative_altitude), 250));

  FlarmTraffic device_traffic{};
  device_traffic.source = FlarmTraffic::SourceType::FLARM;
  device_traffic.valid.Update(basic.clock);
  const bool device_wins = device_traffic.valid &&
    !FlarmTraffic::IsInjectedSource(device_traffic.source);
  ok1(device_wins);

  ok1(StringIsEqual(FlarmTraffic::GetSourceString(
        FlarmTraffic::SourceType::OGN), "OGN"));

  FlarmTraffic online_traffic{};
  online_traffic.source = FlarmTraffic::SourceType::OGN;
  const bool online_wins = !(online_traffic.valid &&
    !FlarmTraffic::IsInjectedSource(online_traffic.source));
  ok1(online_wins);

  FlarmTraffic merged{};
  merged.track_received = true;
  merged.track = RoughAngle(Angle::Degrees(90));
  FlarmTraffic partial = merged;
  partial.track_received = false;
  merged.UpdateOnline(partial);
  ok1(merged.track_received);

  /* Online traffic has no collision alarm. A FLARM alarm stays. */
  FlarmTraffic online_slot{};
  online_slot.source = FlarmTraffic::SourceType::OGN;
  online_slot.alarm_level = FlarmTraffic::AlarmType::URGENT;
  online_slot.UpdateOnline(traffic);
  ok1(online_slot.alarm_level == FlarmTraffic::AlarmType::NONE);

  FlarmTraffic flarm_slot{};
  flarm_slot.source = FlarmTraffic::SourceType::FLARM;
  flarm_slot.alarm_level = FlarmTraffic::AlarmType::URGENT;
  flarm_slot.UpdateOnline(traffic);
  ok1(flarm_slot.alarm_level == FlarmTraffic::AlarmType::URGENT);

  const FlarmId radio = FlarmId::FromValue(0xABCDEFu);
  const FlarmId other = FlarmId::FromValue(0x123456u);
  const FlarmId own_ids[] = { radio };
  ok1(SkyLinesTracking::FlarmTrafficBuilder::IsOwnShipId(own_ids, radio));
  ok1(!SkyLinesTracking::FlarmTrafficBuilder::IsOwnShipId(own_ids, other));
  ok1(!SkyLinesTracking::FlarmTrafficBuilder::IsOwnShipId(
         std::span<const FlarmId>{}, radio));

  const FlarmId multi[] = {
    FlarmId::FromValue(0x111111u),
    FlarmId::FromValue(0x222222u),
  };
  ok1(SkyLinesTracking::FlarmTrafficBuilder::IsOwnShipId(
        multi, FlarmId::FromValue(0x222222u)));
  ok1(!SkyLinesTracking::FlarmTrafficBuilder::IsOwnShipId(
         multi, FlarmId::FromValue(0x333333u)));

  const auto parsed =
    CloudSettings::ParseOwnFlarmIds("ABCDEF, 111111,ABCDEF,zz,222222");
  ok1(parsed.size() == 3);
  ok1(parsed[0] == FlarmId::FromValue(0xABCDEFu));
  ok1(parsed[1] == FlarmId::FromValue(0x111111u));
  ok1(parsed[2] == FlarmId::FromValue(0x222222u));

  char formatted[CloudSettings::OWN_FLARM_IDS_TEXT_SIZE];
  CloudSettings::FormatOwnFlarmIds(parsed, formatted, sizeof(formatted));
  ok1(StringIsEqual(formatted, "ABCDEF,111111,222222"));

  /* Worst-case 8×8-hex ids must fit the format buffer. */
  CloudSettings::OwnFlarmIdList full;
  for (unsigned i = 0; i < CloudSettings::MAX_OWN_FLARM_IDS; ++i)
    full.append(FlarmId::FromValue(0xF0000000u + i));
  CloudSettings::FormatOwnFlarmIds(full, formatted, sizeof(formatted));
  ok1(strlen(formatted) + 1 <= CloudSettings::OWN_FLARM_IDS_TEXT_SIZE);
  ok1(CloudSettings::ParseOwnFlarmIds(formatted).size() ==
      CloudSettings::MAX_OWN_FLARM_IDS);
}

static void
TestTrafficExtensionsWire()
{
  using SkyLinesTracking::TrafficExtensions;

  TrafficExtensions ext{};
  ext.track_deg = 270;
  ext.track_valid = true;
  ext.aircraft_type = 5;
  ext.altitude_valid = false;
  ext.flarm_id = FlarmId::FromValue(0x123456);

  const auto wire = ext.ToWire();
  const auto decoded = TrafficExtensions::FromWire(
    ToBE16(wire.reserved), ToBE32(wire.reserved2));
  ok1(decoded.track_valid);
  ok1(decoded.track_deg == 270u);
  ok1(decoded.aircraft_type == 5u);
  ok1(!decoded.altitude_valid);
  ok1(decoded.flarm_id == ext.flarm_id);

  const auto from_ogn = TrafficExtensions::FromOgn(
    90, true, 1, 0xABCDEFu, true, true);
  const auto ogn_wire = from_ogn.ToWire();
  ok1((ogn_wire.reserved & 0x4000u) != 0);
  ok1((ogn_wire.reserved2 & SkyLinesTracking::FLARM_EXTENSION_VALID) != 0);
  ok1((ogn_wire.reserved2 & 0xFFFFFFu) == 0xABCDEFu);

  const auto round_trip = TrafficExtensions::FromWire(
    ToBE16(ogn_wire.reserved), ToBE32(ogn_wire.reserved2));
  ok1(round_trip.track_valid);
  ok1(round_trip.track_deg == 90u);
  ok1(round_trip.aircraft_type == 1u);
  ok1(round_trip.altitude_valid);
  ok1(round_trip.flarm_id == FlarmId::FromValue(0xABCDEFu));

  /* Legacy wire: pre-extension servers sent reserved/reserved2 as zero. */
  const auto legacy = TrafficExtensions::FromWire(0, 0);
  ok1(legacy.altitude_valid);
  ok1(!legacy.track_valid);
  ok1(legacy.aircraft_type == 0u);
  ok1(!legacy.flarm_id.IsDefined());

  /* Position-only relay: omit extension bits; decode stays compatible. */
  const auto basic = TrafficExtensions::FromOgn(
    0, false, 0, 0, false, true).ToWire();
  ok1(basic.reserved == 0);
  ok1(basic.reserved2 == 0);
  ok1(TrafficExtensions::FromWire(0, 0).altitude_valid);

  /* Golden bytes from the original #TrafficRecordExtensions::FromOgn(). */
  const auto ogn_no_alt = TrafficExtensions::FromOgn(
    270, true, 5, 0, false, false).ToWire();
  ok1(ogn_no_alt.reserved == 0x8B0Eu);
  ok1(ogn_no_alt.reserved2 == 0u);
  ok1(!TrafficExtensions::FromWire(
        ToBE16(ogn_no_alt.reserved), 0).altitude_valid);

  ok1(sizeof(SkyLinesTracking::TrafficResponsePacket::Traffic) == 24);
}

/**
 * PLXVC,LOGBOOK,A entries as an S10 (firmware 9.41) sends them, the
 * part after that prefix: index, count, file, date, start, end, size.
 */
static void
TestLXNanoLogbook()
{
  RecordedFlightInfo info;

  ok1(Nano::ParseLogbookContent("5,81,243VNDX1.igc,03.04.2022,"
                                "11:30:42,11:31:12,4234", info));
  ok1(StringIsEqual(info.internal.lx.nano_filename, "243VNDX1.igc"));
  ok1(info.date == BrokenDate(2022, 4, 3));
  ok1(info.start_time == BrokenTime(11, 30, 42));
  ok1(info.end_time == BrokenTime(11, 31, 12));

  /* most flights: the logger did not record the end */
  ok1(Nano::ParseLogbookContent("80,81,5ATVNDX1.igc,29.10.2025,"
                                "07:35:25,00:00:00,1402159", info));
  ok1(info.start_time == BrokenTime(7, 35, 25));
  ok1(!info.end_time.IsPlausible());

  ok1(!Nano::ParseLogbookContent("80,81,5ATVNDX1.igc,29.10.2025,"
                                 "07:35:25", info));
}

/**
 * The QNH from an S series vario (#3261): the offset in $LXWP3 is
 * linear in the QNH, and $PLXV0,QNH,W carries it exactly.  Sentences
 * as an S10 (firmware 9.41) sent them.
 */
static void
TestLXNAVQNH()
{
  NullPort null;
  Device *device = lx_driver.CreateOnPort(dummy_config, null);
  LXDevice &lx_device = *(LXDevice *)device;
  lx_device.ResetDeviceDetection();

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};

  ok1(device->ParseNMEA("$LXWP1,NINC,30309,9.41,08*0B", basic));
  ok1(lx_device.IsSVario());

  /* QNH 1020 and 1010 hPa set on the vario */
  ok1(device->ParseNMEA("$LXWP3,188,0,2.0,,0,20,5.0,0.5,0,100,-10.0,"
                        "Kestrel 17m,,*15", basic));
  ok1(fabs(basic.settings.qnh.GetHectoPascal() - 1020) < 0.02);

  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$LXWP3,-91,0,2.0,,0,20,5.0,0.5,0,100,-10.0,"
                        "Kestrel 17m,,*01", basic));
  ok1(fabs(basic.settings.qnh.GetHectoPascal() - 1010) < 0.02);

  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$PLXV0,QNH,W,102000*0D", basic));
  ok1(basic.settings.qnh_available);
  ok1(equals(basic.settings.qnh.GetHectoPascal(), 1020));

  /* the order the S10 sends them in: the offset first, then the
     exact value, which must replace the one derived from the offset
     although they are less than 0.5 hPa apart */
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$LXWP3,188,0,2.0,,0,20,5.0,0.5,0,100,-10.0,Kestrel 17m,,*15", basic));
  ok1(device->ParseNMEA("$PLXV0,QNH,W,102000*0D", basic));
  ok1(basic.settings.qnh.GetHectoPascal() == 1020);

  /* an implausible value does not take the valid one away */
  ok1(device->ParseNMEA("$PLXV0,QNH,W,0*3E", basic));
  ok1(basic.settings.qnh_available);
  ok1(basic.settings.qnh.GetHectoPascal() == 1020);

  /* not a number: never a QNH, whatever -ffast-math assumes */
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  device->ParseNMEA("$PLXV0,QNH,W,nan*6F", basic);
  device->ParseNMEA("$PLXV0,QNH,W,inf*6F", basic);
  ok1(!basic.settings.qnh_available);

  /* no creep: the QNH XCSoar sends back (in 0.01 hPa) makes the vario
     report the same offset again */
  bool stable = true;
  for (int feet = -900; feet <= 900; ++feet) {
    basic.Reset();
    basic.clock = TimeStamp{FloatDuration{1}};

    const auto body =
      fmt::format("LXWP3,{},0,2.0,,0,20,5.0,0.5,0,100,-10.0,,,", feet);
    const auto sentence =
      fmt::format("${}*{:02X}", body, NMEAChecksum(body.c_str()));
    if (!device->ParseNMEA(sentence.c_str(), basic)) {
      stable = false;
      continue;
    }

    const double sent =
      std::round(basic.settings.qnh.GetHectoPascal() * 100) / 100;
    if (std::lround((sent - 1013.25) * 8.5 / 0.3048) != feet)
      stable = false;
  }
  ok1(stable);

  delete device;
}

/**
 * $LXWP3 before the vario is identified must not plant the
 * standard-atmosphere QNH, and a link timeout must not forget that
 * an S series offset is linear (#3261).
 */
static void
TestLXNAVQNHModel()
{
  NullPort null;
  Device *device = lx_driver.CreateOnPort(dummy_config, null);
  LXDevice &lx_device = *(LXDevice *)device;

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};

  static constexpr const char *lxwp3_188 =
    "$LXWP3,188,0,2.0,,0,20,5.0,0.5,0,100,-10.0,Kestrel 17m,,*15";
  static constexpr const char *lxwp1_ninc =
    "$LXWP1,NINC,30309,9.41,08*0B";
  static constexpr const char *lxwp1_1606 =
    "$LXWP1,1606,4294967295,1.90,1.00,4294967295*06";

  ok1(device->ParseNMEA(lxwp3_188, basic));
  ok1(!basic.settings.qnh_available);
  ok1(basic.settings.vario_filter_period_available);
  ok1(equals(basic.settings.vario_filter_period, 2.0));

  ok1(device->ParseNMEA(lxwp1_ninc, basic));
  ok1(lx_device.IsSVario());
  ok1(device->ParseNMEA(lxwp3_188, basic));
  ok1(fabs(basic.settings.qnh.GetHectoPascal() - 1020) < 0.02);

  /* detection flags are cleared; the offset model is not */
  lx_device.LinkTimeout();
  ok1(!lx_device.IsSVario());
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA(lxwp3_188, basic));
  const double linear = basic.settings.qnh.GetHectoPascal();
  ok1(fabs(linear - 1020) < 0.02);
  ok1(fabs(linear - 1020.15) > 0.05);

  delete device;

  /* 188 ft through the standard atmosphere is about 1020.15.  The
     linear reading is within 0.5 hPa of that, and must still replace
     it once the port is known to be an S series. */
  device = lx_driver.CreateOnPort(dummy_config, null);
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA(lxwp1_1606, basic));
  ok1(device->ParseNMEA(lxwp3_188, basic));
  const double isa = basic.settings.qnh.GetHectoPascal();
  ok1(fabs(isa - 1020.15) < 0.02);

  ok1(device->ParseNMEA(lxwp1_ninc, basic));
  ok1(device->ParseNMEA(lxwp3_188, basic));
  ok1(fabs(basic.settings.qnh.GetHectoPascal() - 1020) < 0.02);
  ok1(fabs(basic.settings.qnh.GetHectoPascal() - isa) > 0.05);

  /* an exact $PLXV0,QNH is not replaced by the coarse offset */
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA(lxwp1_1606, basic));
  ok1(device->ParseNMEA("$PLXV0,QNH,W,102000*0D", basic));
  ok1(basic.settings.qnh.GetHectoPascal() == 1020);
  ok1(device->ParseNMEA(lxwp1_ninc, basic));
  ok1(device->ParseNMEA(lxwp3_188, basic));
  ok1(basic.settings.qnh.GetHectoPascal() == 1020);

  delete device;
}

/**
 * PutQNH() does not send an S series vario the QNH it reported itself
 * (#3261): that could only round it to what the $LXWP3 offset carries.
 */
static void
TestLXNAVQNHEcho()
{
  DumpPort dump;
  Device *device = lx_driver.CreateOnPort(dummy_config, dump);
  LXDevice &lx_device = *(LXDevice *)device;
  lx_device.ResetDeviceDetection();

  NMEAInfo basic;
  basic.Reset();
  basic.clock = TimeStamp{FloatDuration{1}};
  ok1(device->ParseNMEA("$LXWP1,NINC,30309,9.41,08*0B", basic));
  ok1(device->ParseNMEA("$LXWP3,188,0,2.0,,0,20,5.0,0.5,0,100,-10.0,Kestrel 17m,,*15", basic));

  NullOperationEnvironment env;

  /* the value XCSoar adopted from that offset goes nowhere */
  dump.Clear();
  ok1(device->PutQNH(basic.settings.qnh, env));
  ok1(dump.FindContaining("PLXV0,QNH,W") == nullptr);

  /* a QNH the pilot set in XCSoar does */
  ok1(device->PutQNH(AtmosphericPressure::HectoPascal(1013.25), env));
  ok1(dump.FindContaining("PLXV0,QNH,W,101325") != nullptr);

  delete device;
}

int main()
{
  const auto data_path = MakeTestDriverDataPath();
  SetSingleDataPath(data_path);
  CreateDataPath();

  plan_tests(1107 /* drivers */ + 15 /* ACD configuration */
             + 45 /* PFLAU extended */
             + 18 /* PFLAC for OGN */ + 7 /* PFLAC retry */
             + 40 /* PFLAA v7+ */ + 4 /* PFLAA high speed */
             + 12 /* PFLAE */ + 10 /* PFLAJ */
             + 16 /* PFLAQ */
             + 109 /* LXNav protocol 1.05 */
             + 8 /* SubSecond */ + 4 /* MWVStatus */
             + 5 /* MWVRelativeTrue */ + 4 /* StallRatio */
             + 18 /* AmbientPressureComplement */
             + 16 /* VarioComplement */
             + 12 /* TempHumidityValidity */ + 2 /* ReadGeoAngleNoDot */
             + 13 /* GGAEllipsoid */ + 9 /* EllipsoidComplement */
             + 13 /* GLL */ + 20 /* GSA */ + 23 /* MalformedInput */
             + 30 /* Condor3UDP */ + 10 /* Condor3Spectate */
             + 31 /* FlarmTrafficBuilder */
             + 24 /* TrafficExtensionsWire */
             + 42 /* LK8EX1 */
             + 30 /* LXV7PolarWrite */
             + 12 /* LXEmptyMassBeforePolar */
             + 14 /* LXMaxTakeoffMassBeforePolar */
             + 17 /* FLARMRangeParser */ + 8 /* FLARMRangeRequest */
             + 26 /* DeviceCoordinates */
             + 6 /* FlarmMinimumRange */
             + 23 /* NanoDownloadFlight */
             + 9 /* LXNanoLogbook */
             + 17 /* LXNAVQNH */
             + 25 /* LXNAVQNHModel */
             + 6 /* LXNAVQNHEcho */
             + 43 /* POV */
             + 4 /* InvalidWind */
             + 10 /* CAI302DirectAltitudeMerge */
             + 8 /* LXEosDeclare */
             + 4 /* FlytecFlightList */);
  TestGeneric();
  TestTasman();
  TestLK8EX1();
  TestFLARM();
  TestFlarmMinimumRange();
  TestFLARMRangeParser();
  TestFLARMRangeRequest();
  TestFLARMSimulation();
  TestDeviceCoordinates();
  TestFLARMOGNConfigRetry();
  TestFLARMOGNConfig();
  TestNanoDownloadFlight();
  TestNanoDownloadFlightRecordLength();
  TestAltairRU();
  TestBlueFly();
  TestBorgeltB50();
  TestCAI302();
  TestCAI302DirectAltitudeMerge();
  TestCProbe();
  TestEye();
  TestFlymasterF1();
  TestFlytec();
  TestFlytecFlightList();
  TestLarus();
  TestLeonardo();
  TestLevilAHRS();
  TestLX(lx_driver);
  TestLX(condor_driver, true, true);
  TestLX(condor3_driver, true, false);
  TestCondor3UDP();
  TestCondor3Spectate();
  TestLXEos();
  TestLXEosDeclare();
  TestLXV7();
  TestLXV7POLAR();
  TestLXV7PolarWrite();
  TestLXEmptyMassBeforePolar();
  TestLXMaxTakeoffMassBeforePolar();
  TestLXRadioTransponder();
  TestLXNavDeclare();
  TestILEC();
  TestOpenVario();
  TestVega();
  TestWesterboer();
  TestZander();
  TestFlyNet();
  TestVaulter();
  TestXCTracer();
  TestACD();
  TestACDConfiguration();
  TestXCVario();
  TestLoEFGREN();

  /* XXX the Triadis drivers have too many dependencies, not enabling
     for now */
  //TestDeclare(altair_pro_driver);
  TestDeclare(cai302_driver);
  TestDeclare(ew_driver);
  TestDeclare(ew_microrecorder_driver);
  TestDeclare(posigraph_driver);
  TestDeclare(lx_driver);
  TestDeclare(lx_eos_driver);
  TestDeclare(imi_driver);
  TestDeclare(flarm_driver);
  //TestDeclare(vega_driver);

  /* XXX Volkslogger doesn't do well with this test case */
  //TestDeclare(volkslogger_driver);

  TestFlightList(cai302_driver);
  TestFlightList(lx_driver);
  TestFlightList(lx_eos_driver);
  TestFlightList(imi_driver);

  TestSubSecondPrecision();
  TestMWVStatus();
  TestMWVRelativeTrue();
  TestStallRatioComplement();
  TestAmbientPressureComplement();
  TestVarioComplement();
  TestTemperatureHumidityValidity();
  TestGGAEllipsoidAltitude();
  TestEllipsoidAltitudeValidity();
  TestReadGeoAngleNoDot();
  TestGLL();
  TestGSA();
  TestMalformedInput();
  TestFlarmTrafficBuilder();
  TestTrafficExtensionsWire();
  TestLXNanoLogbook();
  TestLXNAVQNH();
  TestLXNAVQNHModel();
  TestLXNAVQNHEcho();

  DeinitialiseDataPath();
  Directory::Remove(data_path);
  return exit_status();
}
