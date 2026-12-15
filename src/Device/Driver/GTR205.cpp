// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * Driver for the Garmin GTR 205 COM radio "$PGRMC" sentence set.
 *
 * Protocol specification: Garmin GTR 205x Installation Manual
 * 190-02766-21, section 8.2
 * (https://static.garmin.com/pumac/190-02766-21_03.pdf); the same
 * "$PGRMC" format is spoken over BLE by SD-Link adapters
 * (https://sdlink.de/en/developer/#integration, MIT-licensed test
 * vectors).
 */

#include "Device/Driver/GTR205.hpp"
#include "Device/Driver/GTR205/Protocol.hpp"
#include "Device/Driver.hpp"
#include "Device/Port/Port.hpp"
#include "NMEA/Info.hpp"
#include "Radio/RadioFrequency.hpp"
#include "util/CharUtil.hxx"

#include <chrono>
#include <cstring>
#include <string_view>

/**
 * Garmin GTR 205 COM radio driver for the "$PGRMC" sentence set
 * (GTR 205x Installation Manual 190-02766-21, section 8.2).
 *
 * PortWriteNMEA() is deliberately not used for output: it appends a
 * NMEA-0183 asterisk checksum, while "$PGRMC" sentences carry their
 * own two-character sum checksum and no asterisk.
 */
class GTR205Device final : public AbstractDevice {
  static constexpr auto WRITE_TIMEOUT = std::chrono::seconds(1);

  /** "$PGRMC01" status data length (see GTR205::ParseStatus) */
  static constexpr std::size_t STATUS_DATA_SIZE = 10;

  Port &port;

public:
  explicit GTR205Device(Port &_port) noexcept
    : port(_port) {}

private:
  /**
   * Send a complete "$PGRMC" sentence: the PGRMC checksum and CR LF
   * are appended to #body (which starts with '$' and has no checksum
   * yet).
   */
  void Send(std::string_view body, OperationEnvironment &env) {
    char buffer[32];
    const std::size_t length = body.size();
    std::memcpy(buffer, body.data(), length);
    char *end = GTR205::AppendChecksum(buffer, length);
    *end++ = '\r';
    *end++ = '\n';
    port.FullWrite(std::string_view(buffer, end - buffer), env,
                   WRITE_TIMEOUT);
  }

  /**
   * Send a "set frequency" sentence ("$PGRMC" + id + m k mode o).
   * When #name forms a valid station identifier (uppercase letters
   * and digits only, per the manual's Tables 8-17/8-18), the extended
   * form with a 4-character station identifier and a frequency-type
   * character is used; otherwise the bare form is sent.
   *
   * @param bare_id "00" for the active, "01" for the standby frequency
   * @param named_id "15" for the active, "16" for the standby frequency
   * @param mode transceiver function: 'N' = normal, 'M' = monitor,
   * '0' = unchanged
   */
  bool PutFrequency(std::string_view bare_id, std::string_view named_id,
                    RadioFrequency frequency, char mode,
                    const char *name, OperationEnvironment &env) {
    char station[4] = {' ', ' ', ' ', ' '};
    bool named = false;
    if (name != nullptr && *name != 0) {
      named = true;
      std::size_t i = 0;
      for (const char *p = name; *p != 0; ++p) {
        const char c = ToUpperASCII(*p);
        if (!IsUpperAlphaNumericASCII(c)) {
          /* not representable as a station identifier (e.g. inner
             spaces): fall back to the bare command */
          named = false;
          break;
        }
        if (i < 4)
          station[i++] = c;
      }
      if (i == 0)
        named = false;
    }

    char buffer[32];
    char *end = GTR205::FormatSetFrequency(buffer,
                                           named ? named_id : bare_id,
                                           frequency, mode);
    if (end == nullptr)
      return false;

    if (named) {
      for (char c : station)
        *end++ = c;
      /* frequency-type character: '>' = "no type specified" (the
         caller has no service type for the frequency) */
      *end++ = '>';
    }

    Send(std::string_view(buffer, end - buffer), env);
    return true;
  }

public:
  /**
   * Parse a "$PGRMC01" COM transceiver status sentence into
   * #info.settings.
   */
  bool ParseNMEA(const char *line, NMEAInfo &info) override {
    const std::string_view sentence{line};

    if (!GTR205::VerifyChecksum(sentence))
      return false;

    constexpr std::string_view STATUS_ID = "01";
    if (sentence.size() != GTR205::PREFIX.size() + STATUS_ID.size() +
        STATUS_DATA_SIZE + 2 ||
        sentence.substr(GTR205::PREFIX.size(), STATUS_ID.size()) != STATUS_ID)
      return false;

    GTR205::ComStatus status;
    if (!GTR205::ParseStatus(sentence.substr(GTR205::PREFIX.size() +
                                            STATUS_ID.size(),
                                            STATUS_DATA_SIZE), status))
      return false;

    info.settings.has_active_frequency.Update(info.clock);
    info.settings.active_frequency = status.active_frequency;
    info.settings.has_standby_frequency.Update(info.clock);
    info.settings.standby_frequency = status.standby_frequency;
    return true;
  }

  bool PutActiveFrequency(RadioFrequency frequency,
                          const char *name,
                          OperationEnvironment &env) override {
    /* id "00" = set active frequency; mode '0' leaves the transceiver
       function unchanged, so monitor mode (e.g. listening to ATIS on
       standby) is not switched off; with a station name the extended
       id "15" is used */
    return PutFrequency("00", "15", frequency, '0', name, env);
  }

  bool PutStandbyFrequency(RadioFrequency frequency,
                           const char *name,
                           OperationEnvironment &env) override {
    /* id "01" = set standby frequency, transceiver function
       unchanged; with a station name the extended id "16" is used */
    return PutFrequency("01", "16", frequency, '0', name, env);
  }

  bool ExchangeRadioFrequencies(OperationEnvironment &env,
                                NMEAInfo &info) override {
    /* id "19", key 'F' = flip-flop key (swap active/standby) */
    Send("$PGRMC19F", env);

    /* Optimistic update: the radio confirms the swap with a new
       "$PGRMC01" status sentence. */
    auto &settings = info.settings;
    const auto old_freq = settings.active_frequency;
    const auto old_name = settings.active_freq_name;
    settings.active_frequency = settings.standby_frequency;
    settings.active_freq_name = settings.standby_freq_name;
    settings.standby_frequency = old_freq;
    settings.standby_freq_name = old_name;
    settings.has_active_frequency.Update(info.clock);
    settings.has_standby_frequency.Update(info.clock);
    settings.swap_frequencies.Update(info.clock);
    return true;
  }
};

static Device *
GTR205CreateOnPort([[maybe_unused]] const DeviceConfig &config,
                   Port &com_port)
{
  return new GTR205Device(com_port);
}

const DeviceRegister gtr205_driver = {
  "GTR205",
  "Garmin GTR 205",
  /* the radio may stay quiet for a long time */
  DeviceRegister::NO_TIMEOUT |
  DeviceRegister::RECEIVE_SETTINGS |
  DeviceRegister::SEND_SETTINGS,
  GTR205CreateOnPort,
};
