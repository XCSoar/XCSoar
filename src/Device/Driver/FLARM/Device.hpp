// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "BinaryProtocol.hpp"
#include "util/AllocatedArray.hxx"
#include "Device/Driver.hpp"
#include "Device/SettingsMap.hpp"

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>

class Port;
struct Declaration;
class OperationEnvironment;
class RecordedFlightList;
struct RecordedFlightInfo;
class NMEAInputLine;
struct FlarmRange;

class FlarmDevice: public AbstractDevice
{
  enum class Mode : uint8_t {
    UNKNOWN,
    NMEA,
    TEXT,
    BINARY,
  };

  Port &port;

  Mode mode = Mode::UNKNOWN;
  bool was_binary = false;

  /**
   * The settings the XCSoar Cloud needs to forward fixes to the Open
   * Glider Network, one bit each (#OGNConfig).
   */
  enum OGNConfig : uint8_t {
    OGN_RADIOID = 0x1,
    OGN_ACFT = 0x2,
    OGN_PRIV = 0x4,
    OGN_NOTRACK = 0x8,
    OGN_ALL = 0xf,
  };

  /**
   * Which of the #OGNConfig settings the FLARM has answered since the
   * link was established.  XCSoar forgets them with the rest of the
   * FLARM data when the FLARM falls silent, and the request sent then
   * gets no answer, so OnSysTicker() asks again.  Written by the port
   * thread, reset by LinkTimeout().
   */
  std::atomic<uint8_t> ogn_config_received = 0;

  /**
   * OnSysTicker() calls (about one per second) until the #OGNConfig
   * settings are requested again, and how many more requests may be
   * sent; an old FLARM that does not know a setting answers each
   * request with an error.
   */
  unsigned ogn_config_countdown = OGN_CONFIG_RETRY_TICKS;
  unsigned ogn_config_requests_left = OGN_CONFIG_MAX_RETRIES;

  static constexpr unsigned OGN_CONFIG_RETRY_TICKS = 30;
  static constexpr unsigned OGN_CONFIG_MAX_RETRIES = 10;

  uint16_t sequence_number = 0;

  /**
   * Settings that were received in PDVSC sentences.
   */
  DeviceSettingsMap<std::string> settings;

private:
  bool is_power_flarm = false;

public:
  FlarmDevice(Port &_port)
    :port(_port) {}

  /**
   * Sets the PowerFLARM device capabilities status.
   */
  void SetPowerFlarm(bool state) { is_power_flarm = state; }

  /**
   * Checks if the connected hardware features PowerFLARM capabilities.
   *
   * @return True if task declaration limits can safely be bypassed.
   */
  bool IsPowerFlarm() const { return is_power_flarm; }

  /**
   * Write a setting to the FLARM.
   */
  void SendSetting(const char *name, const char *value,
                   OperationEnvironment &env);

  /**
   * Request an array of settings from FLARM.
   * 
   * @return true if successful.
   */
  bool RequestAllSettings(const char* const* settings, OperationEnvironment &env);

  /**
   * Request a setting from the FLARM.  The FLARM will send the value,
   * but this method will not wait for that.
   *
   * @return true if sending the command has succeeded (it does not
   * indicate whether the FLARM has understood and processed it)
   */
  void RequestSetting(const char *name, OperationEnvironment &env);

  /**
   * Wait for FLARM to send a setting.
   * @timeout the timeout in milliseconds.
   *
   * @return true if the settings were received, false if a timeout occured.
   */
  bool WaitForSetting(const char *name, unsigned int timeout_ms);

  /**
   * Check if setting exists
   * 
   * @return true if setting exists
   */
  bool SettingExists(const char *name) noexcept;

  /**
   * Look up the given setting in the table of received values.  The
   * first element is a "found" flag, and if that is true, the second
   * element is the value.
   */
  [[gnu::pure]]
  std::optional<std::string> GetSetting(const char *name) const noexcept;

  /**
   * Get unsigned value from setting string.
   */
  unsigned GetUnsignedValue(const char *name, unsigned default_value);

protected:
  bool TextMode(OperationEnvironment &env);
  bool BinaryMode(OperationEnvironment &env);

  bool ParsePFLAC(NMEAInputLine &line, NMEAInfo &info);

public:
  /* virtual methods from class Device */
  void LinkTimeout() override;
  void OnSysTicker() override;
  bool EnableNMEA(OperationEnvironment &env) override;
  bool ParseNMEA(const char *line, struct NMEAInfo &info) override;

  bool Declare(const Declaration &declaration, const Waypoint *home,
               OperationEnvironment &env) override;
  bool PutPilotEvent(OperationEnvironment &env) override;

  bool GetPilot(char *buffer, size_t length, OperationEnvironment &env);
  bool SetPilot(const char *pilot_name, OperationEnvironment &env);
  bool GetCoPilot(char *buffer, size_t length, OperationEnvironment &env);
  bool SetCoPilot(const char *copilot_name, OperationEnvironment &env);
  bool GetPlaneType(char *buffer, size_t length, OperationEnvironment &env);
  bool SetPlaneType(const char *plane_type, OperationEnvironment &env);
  bool GetPlaneRegistration(char *buffer, size_t length,
                            OperationEnvironment &env);
  bool SetPlaneRegistration(const char *registration,
                            OperationEnvironment &env);
  bool GetCompetitionId(char *buffer, size_t length,
                        OperationEnvironment &env);
  bool SetCompetitionId(const char *competition_id,
                        OperationEnvironment &env);
  bool GetCompetitionClass(char *buffer, size_t length,
                           OperationEnvironment &env);
  bool SetCompetitionClass(const char *competition_class,
                           OperationEnvironment &env);

  /**
   * Read PFLAC DEVTYPE.  Stops the port thread first, so the answer
   * is not consumed by the NMEA parser.
   */
  bool ReadDeviceType(char *buffer, size_t length,
                      OperationEnvironment &env);

  bool GetStealthMode(bool &enabled, OperationEnvironment &env);
  bool SetStealthMode(bool enabled, OperationEnvironment &env);
  bool GetRange(unsigned &range, OperationEnvironment &env);
  bool SetRange(unsigned range, OperationEnvironment &env);
  bool GetBaudRate(unsigned &baud_id, OperationEnvironment &env);
  bool SetBaudRate(unsigned baud_id, OperationEnvironment &env);

  void Restart(OperationEnvironment &env);

  /**
   * Start a FLARM simulation scenario (PFLAF).
   * Not available on Classic FLARM or while in flight.
   *
   * Throws if the FLARM refuses the scenario (with its error type
   * in the message) or does not answer.
   *
   * @param scenario 1-6, see FTD-012 for descriptions
   */
  void RunSimulation(unsigned scenario, OperationEnvironment &env);

  /**
   * Read the radio range statistics (PFLAN,R,RANGE).  PowerFLARM
   * only; a Classic FLARM does not answer.
   *
   * Throws on error.
   *
   * @return false if the answer did not arrive completely in time,
   * e.g. from a Classic FLARM
   */
  bool ReadRangeStatistics(FlarmRange &range, OperationEnvironment &env);

  /**
   * Reset the radio range statistics (PFLAN,S,RESET), e.g. after an
   * antenna change.  PowerFLARM only.
   *
   * Throws on error.
   *
   * @return false if the device did not confirm in time
   */
  bool ResetRangeStatistics(OperationEnvironment &env);

private:
  /**
   * Ask the FLARM for the #OGNConfig settings.
   */
  void RequestOGNConfig(OperationEnvironment &env);

  /**
   * Sends the supplied sentence with a $ prepended and a line break appended
   */
  void Send(const char *sentence, OperationEnvironment &env);
  bool Receive(const char *prefix, char *buffer, size_t length,
               OperationEnvironment &env,
               std::chrono::steady_clock::duration timeout);

  bool GetConfig(const char *setting, char *buffer, size_t length,
                 OperationEnvironment &env);
  bool SetConfig(const char *setting, const char *value,
                 OperationEnvironment &env);

  bool DeclareInternal(const Declaration &declaration,
                       OperationEnvironment &env);

  void SendEscaped(std::span<const std::byte> src,
                   OperationEnvironment &env,
                   std::chrono::steady_clock::duration timeout) {
    FLARM::SendEscaped(port, src, env, timeout);
  }

  bool ReceiveEscaped(std::span<std::byte> dest,
                      OperationEnvironment &env,
                      std::chrono::steady_clock::duration timeout) {
    return FLARM::ReceiveEscaped(port, dest, env, timeout);
  }

  /**
   * Send the byte that is used to signal that start of a new frame
   */
  void SendStartByte();

  /**
   * Waits for a certain amount of time until the next frame start signal byte
   * is received
   *
   * Throws on error.
   */
  void WaitForStartByte(OperationEnvironment &env,
                        std::chrono::steady_clock::duration timeout);

  /**
   * Convenience function. Returns a pre-populated FrameHeader instance that is
   * ready to be sent by the SendFrameHeader() function.
   * @param message_type Message type of the FrameHeader
   * @param data Optional pointer to the first byte of the payload. Used for
   * CRC calculations.
   * @param length Optional length of the payload
   * @return An initialized FrameHeader instance
   */
  FLARM::FrameHeader PrepareFrameHeader(FLARM::MessageType message_type,
                                        std::span<const std::byte> payload={}) noexcept;

  /**
   * Sends a FrameHeader to the port. Remember that a StartByte should be
   * sent first!
   * @param header FrameHeader that should be sent.
   */
  void SendFrameHeader(const FLARM::FrameHeader &header,
                       OperationEnvironment &env,
                       std::chrono::steady_clock::duration timeout);

  /**
   * Reads a FrameHeader from the port. This should only be done directly
   * after receiving a StartByte!
   * @param header FrameHeader instance that should be filled
   * @return True if the header was received successfully, False if a timeout
   * or any transfer problems occurred
   */
  bool ReceiveFrameHeader(FLARM::FrameHeader &header,
                          OperationEnvironment &env,
                          std::chrono::steady_clock::duration timeout);

  /**
   * Waits for an ACK or NACK message from the FLARM with the right
   * sequence number
   * @param sequence_number Sequence Number that is supposed to be received
   * @param data An AllocatedArray where the received payload will be stored in
   * @param length The length of the received payload
   * @return Message type if N(ACK) was received properly, otherwise 0x00
   */
  FLARM::MessageType
  WaitForACKOrNACK(uint16_t sequence_number, AllocatedArray<std::byte> &data,
                   uint16_t &length,
                   OperationEnvironment &env,
                   std::chrono::steady_clock::duration timeout);

  /**
   * Waits for an ACK or NACK message from the FLARM with the right
   * sequence number
   * @param sequence_number Sequence Number that is supposed to be received
   * @return Message type if N(ACK) was received properly, otherwise 0x00
   */
  FLARM::MessageType WaitForACKOrNACK(uint16_t sequence_number,
                                      OperationEnvironment &env,
                                      std::chrono::steady_clock::duration timeout);

  /**
   * Waits for an ACK message from the FLARM with the right sequence number
   * @param sequence_number Sequence Number that is supposed to be received
   * @return True if the ACK message was properly received, False otherwise
   */
  bool WaitForACK(uint16_t sequence_number,
                  OperationEnvironment &env,
                  std::chrono::steady_clock::duration timeout);

  /**
   * "Pings" the connected FLARM device in binary mode to see if the transfer
   * mode switched worked.
   * @return True if the FLARM responded properly to the ping, False otherwise
   */
  bool BinaryPing(OperationEnvironment &env,
                  std::chrono::steady_clock::duration timeout);

  enum class BinaryPingResult : uint8_t {
    ACK,
    REFUSED,
    TIMEOUT,
  };

  /**
   * Binary ping that also watches @p matcher.  A completed
   * "$PFLAX,A,ERROR,NOTSUPPORTED" sentence is REFUSED; the device
   * stayed in NMEA and further binary frames will not be answered.
   */
  BinaryPingResult
  BinaryPingWatch(OperationEnvironment &env,
                  std::chrono::steady_clock::duration timeout,
                  FLARM::PFLAXNotSupportedMatcher &matcher);

  /**
   * "Resets the device. The only way to resume normal operation."
   */
  void BinaryReset(OperationEnvironment &env,
                   std::chrono::steady_clock::duration timeout);

  /**
   * Sends a SelectRecord message to the Flarm
   * @param record_number Number of the record
   * @return ACK if record exists, NACK if record does not exist,
   * ERROR in case of timeout or transfer error
   */
  FLARM::MessageType SelectFlight(uint8_t record_number,
                                  OperationEnvironment &env);

  /**
   * Sends a GetRecordInfo message to the Flarm and parses the output
   * @param flight RecordedFlightInfo instance to parse into
   * @return True if received and parsed successfully, otherwise False
   */
  bool ReadFlightInfo(RecordedFlightInfo &flight, OperationEnvironment &env);

  /**
   * Sends GetIGCData messages to the Flarm and downloads the currently
   * selected flight
   * @param path Path to the IGC file to write into
   * @return True if received and written successfully, otherwise False
   */
  bool DownloadFlight(Path path, OperationEnvironment &env);

public:
  /**
   * Reads a RecordedFlightList from the Flarm
   * @param flight_list RecordedFlightList that should be filled
   * @return True if received and parsed successfully, otherwise False
   */
  bool ReadFlightList(RecordedFlightList &flight_list,
                      OperationEnvironment &env) override;

  /**
   * Downloads a flight from the Flarm into an IGC file
   * @param flight A RecordedFlightInfo instance with internal.flarm set
   * @param path Path to the IGC file to write into
   * @return True if received and written successfully, otherwise False
   */
  bool DownloadFlight(const RecordedFlightInfo &flight, Path path,
                      OperationEnvironment &env) override;
};
