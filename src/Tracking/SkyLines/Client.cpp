// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Client.hpp"
#include "Handler.hpp"
#include "Assemble.hpp"
#include "Protocol.hpp"
#include "Import.hpp"
#include "TrafficExtensions.hpp"
#include "util/ByteOrder.hxx"
#include "Math/Angle.hpp"
#include "Geo/GeoPoint.hpp"
#include "event/Call.hxx"
#include "net/StaticSocketAddress.hxx"
#include "net/UniqueSocketDescriptor.hxx"
#include "util/CRC16CCITT.hpp"
#include "util/UTF8.hpp"

#include <span>
#include <string>

void
SkyLinesTracking::Client::Open(Cares::Channel &cares, const char *server,
                               unsigned port)
{
  BlockingCall(GetEventLoop(), [this, &cares, server, port](){
    InternalClose();

    Cares::SimpleHandler &resolver_handler = *this;
    resolver.emplace(resolver_handler, port);
    resolver->Start(cares, server);
  });
}

bool
SkyLinesTracking::Client::Open(SocketAddress _address)
{
  assert(_address.IsDefined());

  Close();

  address = _address;

  UniqueSocketDescriptor socket;
  if (!socket.Create(address.GetFamily(), SOCK_DGRAM, 0))
    return false;

  // TODO: bind?

  if (handler != nullptr) {
    BlockingCall(GetEventLoop(), [&socket, this](){
      socket_event.Open(socket.Release());
      socket_event.ScheduleRead();
    });

    handler->OnSkyLinesReady();
  }

  return true;
}

void
SkyLinesTracking::Client::InternalClose() noexcept
{
  const std::lock_guard lock{mutex};
  socket_event.Close();
  resolver.reset();
}

void
SkyLinesTracking::Client::Close()
{
  BlockingCall(GetEventLoop(), [this](){ InternalClose(); });
}

void
SkyLinesTracking::Client::SendFix(const NMEAInfo &basic)
{
  assert(key != 0);

  SendPacket(ToFix(key, basic));
}

void
SkyLinesTracking::Client::SendPing(uint16_t id)
{
  assert(key != 0);

  SendPacket(MakePing(key, id));
}

void
SkyLinesTracking::Client::SendThermal(uint32_t time,
                                      ::GeoPoint bottom_location,
                                      int bottom_altitude,
                                      ::GeoPoint top_location,
                                      int top_altitude,
                                      double lift)
{
  assert(key != 0);

  SendPacket(MakeThermalSubmit(key, time,
                               bottom_location, bottom_altitude,
                               top_location, top_altitude,
                               lift));
}

void
SkyLinesTracking::Client::SendThermalRequest()
{
  assert(key != 0);

  SendPacket(MakeThermalRequest(key));
}

void
SkyLinesTracking::Client::SendTrafficRequest(bool followees, bool club,
                                             bool near_)
{
  assert(key != 0);

  SendPacket(MakeTrafficRequest(key, followees, club, near_));
}

void
SkyLinesTracking::Client::SendTrafficRequest(bool followees, bool club,
                                             bool near_,
                                             ::GeoPoint location,
                                             int altitude,
                                             uint32_t cookie)
{
  assert(key != 0);

  SendPacket(MakeLocatedTrafficRequest(key, followees, club, near_,
                                      location, altitude, cookie));
}

void
SkyLinesTracking::Client::SendUserNameRequest(uint32_t user_id)
{
  assert(key != 0);

  SendPacket(MakeUserNameRequest(key, user_id));
}

inline void
SkyLinesTracking::Client::OnTrafficReceived(const TrafficResponsePacket &packet,
                                            size_t length)
{
  if (length < sizeof(packet))
    return;

  const unsigned n = packet.traffic_count;
  const std::span<const TrafficResponsePacket::Traffic>
    list((const TrafficResponsePacket::Traffic *)(&packet + 1), n);

  if (length != sizeof(packet) + n * sizeof(list.front()))
    return;

  for (const auto &traffic : list) {
    const auto ext = TrafficExtensions::FromWire(traffic.reserved,
                                                 traffic.reserved2);
    handler->OnTraffic(FromBE32(traffic.pilot_id),
                       FromBE32(traffic.time),
                       ImportGeoPoint(traffic.location),
                       (int16_t)FromBE16(traffic.altitude),
                       ext.altitude_valid,
                       traffic_source,
                       ext.track_deg, ext.track_valid,
                       ext.flarm_id, ext.aircraft_type);
  }
}

inline void
SkyLinesTracking::Client::OnUserNameReceived(const UserNameResponsePacket &packet,
                                             size_t length)
{
  if (length < sizeof(packet) || length != sizeof(packet) + packet.name_length)
    return;

  /* the name follows the UserNameResponsePacket object */
  const char *_name = (const char *)(&packet + 1);
  const std::string name(_name, packet.name_length);
  if (!ValidateUTF8(name.c_str()))
    return;

  handler->OnUserName(FromBE32(packet.user_id), name.c_str());
}

inline void
SkyLinesTracking::Client::OnWaveReceived(const WaveResponsePacket &packet,
                                         size_t length)
{
  if (length < sizeof(packet))
    return;

  const unsigned n = packet.wave_count;
  std::span<const Wave> waves((const Wave *)(&packet + 1), n);
  if (length != sizeof(packet) + waves.size() * sizeof(waves.front()))
    return;

  for (const auto &wave : waves)
    handler->OnWave(FromBE32(wave.time),
                    ImportGeoPoint(wave.a), ImportGeoPoint(wave.b),
                    traffic_source);
}

inline void
SkyLinesTracking::Client::OnThermalReceived(const ThermalResponsePacket &packet,
                                            size_t length)
{
  if (length < sizeof(packet))
    return;

  const unsigned n = packet.thermal_count;
  std::span<const Thermal> thermals((const Thermal *)(&packet + 1), n);
  if (length != sizeof(packet) + thermals.size() * sizeof(thermals.front()))
    return;

  for (const auto &thermal : thermals)
    handler->OnThermal(FromBE32(thermal.time),
                       AGeoPoint(ImportGeoPoint(thermal.bottom_location),
                                 FromBE16(thermal.bottom_altitude)),
                       AGeoPoint(ImportGeoPoint(thermal.top_location),
                                 FromBE16(thermal.top_altitude)),
                       FromBE16(thermal.lift) / 256.,
                       traffic_source);
}

inline void
SkyLinesTracking::Client::OnDatagramReceived(void *data, size_t length)
{
  Header &header = *(Header *)data;
  if (length < sizeof(header))
    return;

  const uint16_t received_crc = FromBE16(header.crc);
  header.crc = 0;

  const uint16_t calculated_crc = UpdateCRC16CCITT(data, length, 0);
  if (received_crc != calculated_crc)
    return;

  const ACKPacket &ack = *(const ACKPacket *)data;
  const TrafficResponsePacket &traffic = *(const TrafficResponsePacket *)data;
  const UserNameResponsePacket &user_name =
    *(const UserNameResponsePacket *)data;
  const auto &wave = *(const WaveResponsePacket *)data;
  const auto &thermal = *(const ThermalResponsePacket *)data;

  switch ((Type)FromBE16(header.type)) {
  case PING:
  case FIX:
  case TRAFFIC_REQUEST:
  case USER_NAME_REQUEST:
  case WAVE_SUBMIT:
  case WAVE_REQUEST:
  case THERMAL_SUBMIT:
  case THERMAL_REQUEST:
    break;

  case ACK:
    if (length >= sizeof(ack))
      handler->OnAck(FromBE16(ack.id), FromBE32(ack.flags));
    break;

  case TRAFFIC_RESPONSE:
    OnTrafficReceived(traffic, length);
    break;

  case USER_NAME_RESPONSE:
    OnUserNameReceived(user_name, length);
    break;

  case WAVE_RESPONSE:
    OnWaveReceived(wave, length);
    break;

  case THERMAL_RESPONSE:
    OnThermalReceived(thermal, length);
    break;
  }
}

void
SkyLinesTracking::Client::OnSocketReady(unsigned) noexcept
{
  std::byte buffer[4096];
  ssize_t nbytes;
  StaticSocketAddress source_address;

  while ((nbytes = GetSocket().ReadNoWait(std::span{buffer}, source_address)) > 0)
    if (source_address == address)
      OnDatagramReceived(buffer, nbytes);

  // TODO check for errors?
}

/**
 * Does this host have a route to the address?  connect() on a UDP
 * socket sends nothing, it only fails if there is no route.
 */
static bool
IsReachable(SocketAddress address) noexcept
{
  UniqueSocketDescriptor socket;
  return socket.Create(address.GetFamily(), SOCK_DGRAM, 0) &&
    socket.Connect(address);
}

void
SkyLinesTracking::Client::OnResolverSuccess(std::forward_list<AllocatedSocketAddress> addresses) noexcept
{
  {
    const std::lock_guard lock{mutex};
    resolver.reset();
  }

  if (addresses.empty()) {
    if (handler != nullptr)
      handler->OnSkyLinesError(std::make_exception_ptr(std::runtime_error("No address")));
    return;
  }

  /* the DNS often returns the IPv6 address first; on a network without
     IPv6 (many mobile networks) every packet sent there would be lost
     silently, so pick the first address this host can reach */
  for (const auto &address : addresses) {
    if (IsReachable(address)) {
      Open(address);
      return;
    }
  }

  if (handler != nullptr)
    handler->OnSkyLinesError(std::make_exception_ptr(std::runtime_error("No reachable address")));
}

void
SkyLinesTracking::Client::OnResolverError(std::exception_ptr error) noexcept
{
  {
    const std::lock_guard lock{mutex};
    resolver.reset();
  }

  if (handler != nullptr)
    handler->OnSkyLinesError(std::move(error));
}
