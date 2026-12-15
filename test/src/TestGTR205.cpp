// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * TAP tests for the Garmin "$PGRMC" COM-radio protocol codec
 * (src/Device/Driver/GTR205/Protocol.hpp).
 *
 * Reference: GTR 205x Installation Manual 190-02766-21, section 8.2
 * (public Garmin PDF).  The manual's examples carry a <chksm>
 * placeholder, so the checksum vectors below are hand-computed from
 * the documented rule (sum mod 256, nibbles encoded as +0x30) and must
 * be confirmed against a real capture.
 */

#include "Device/Config.hpp"
#include "Device/Driver.hpp"
#include "Device/Driver/GTR205.hpp"
#include "Device/Driver/GTR205/Protocol.hpp"
#include "Device/Port/Port.hpp"
#include "io/NullDataHandler.hpp"
#include "NMEA/Info.hpp"
#include "Operation/Operation.hpp"
#include "TestUtil.hpp"

#include <cstring>
#include <string>

using GTR205::ComStatus;

/* sum of "00G4N0": 0x30+0x30+0x47+0x34+0x4E+0x30 = 0x159 -> 0x59 */
static_assert(GTR205::Checksum("00G4N0") == 0x59);
/* published SD-Link test vector: sum of "16XWN3EDDF1" = 0x2DB -> 0xDB */
static_assert(GTR205::Checksum("16XWN3EDDF1") == 0xDB);
static_assert(GTR205::Checksum("") == 0x00);

static const DeviceConfig dummy_config = DeviceConfig();

/** A Port that captures everything written to it. */
class CapturePort final : public Port {
  std::string output;

public:
  explicit CapturePort(DataHandler &handler) noexcept
    : Port(nullptr, handler) {}

  PortState GetState() const noexcept override { return PortState::READY; }
  std::size_t Write(std::span<const std::byte> src) override {
    output.append(reinterpret_cast<const char *>(src.data()), src.size());
    return src.size();
  }
  bool Drain() override { return true; }
  void Flush() override {}
  unsigned GetBaudrate() const noexcept override { return 9600; }
  void SetBaudrate(unsigned) override {}
  bool StopRxThread() override { return true; }
  bool StartRxThread() override { return true; }
  std::size_t Read(std::span<std::byte>) override { return 0; }
  void WaitRead(std::chrono::steady_clock::duration) override {}

  const std::string &GetOutput() const noexcept { return output; }
  void Clear() noexcept { output.clear(); }
};

/** Append the PGRMC checksum and CR LF to a "$PGRMC" sentence body. */
static std::string
ExpectedSentence(const char *body)
{
  char buffer[32];
  std::strcpy(buffer, body);
  char *end = GTR205::AppendChecksum(buffer, std::strlen(buffer));
  *end++ = '\r';
  *end++ = '\n';
  *end = 0;
  return buffer;
}

int main()
{
  plan_tests(58);

  /* --- checksum ------------------------------------------------- */

  ok1(GTR205::Checksum("00G4N0") == 0x59);

  char cc[3] = {0, 0, 0};
  GTR205::EncodeChecksum(0x59, cc);
  ok1(std::strcmp(cc, "59") == 0);

  /* every encoded checksum character is in 0x30..0x3F */
  {
    bool in_range = true;
    for (unsigned i = 0; i < 256; ++i) {
      GTR205::EncodeChecksum(static_cast<uint8_t>(i), cc);
      if (cc[0] < 0x30 || cc[0] > 0x3F || cc[1] < 0x30 || cc[1] > 0x3F)
        in_range = false;
    }
    ok1(in_range);
  }

  /* --- encode set-frequency (manual worked examples) ----------- */

  char buffer[32];

  /* $PGRMC00G4N0 = set active 119.100 MHz, normal mode */
  char *end = GTR205::FormatSetFrequency(buffer, "00",
                                        RadioFrequency::FromKiloHertz(119100),
                                        'N');
  ok1(end != nullptr);
  *end = 0;
  ok1(std::strcmp(buffer, "$PGRMC00G4N0") == 0);

  /* standby 124.565 MHz (8.33 kHz offset .015 -> '3') */
  end = GTR205::FormatSetFrequency(buffer, "01",
                                   RadioFrequency::FromKiloHertz(124565),
                                   'R');
  ok1(end != nullptr);
  *end = 0;
  ok1(std::strcmp(buffer, "$PGRMC01LFR3") == 0);

  /* undefined frequency is rejected */
  ok1(GTR205::FormatSetFrequency(buffer, "00", RadioFrequency::Null(),
                                 'N') == nullptr);

  /* --- frequency triple encoding -------------------------------- */

  char m, k, o;
  GTR205::FormatFrequency(RadioFrequency::FromKiloHertz(118005), m, k, o);
  ok1(m == 'F' && k == '0' && o == '1'); /* 118.005 MHz: 'F' = 118 - 0x30 */

  GTR205::FormatFrequency(RadioFrequency::FromKiloHertz(118010), m, k, o);
  ok1(o == '2');
  GTR205::FormatFrequency(RadioFrequency::FromKiloHertz(118015), m, k, o);
  ok1(o == '3');

  /* --- decode status $PGRMC01 (manual example) ----------------- */

  /* $PGRMC01G4LFR08303 = active 119.100, standby 124.565, RX,
     squelch auto, 8.33 kHz spacing, offsets 0 and 3 */
  ComStatus status;
  ok1(GTR205::ParseStatus("G4LFR08303", status));
  ok1(status.active_frequency == RadioFrequency::FromKiloHertz(119100));
  ok1(status.standby_frequency == RadioFrequency::FromKiloHertz(124565));
  ok1(status.mode == 'R' && status.squelch == 0 && status.spacing_833);

  /* 25 kHz spacing */
  ok1(GTR205::ParseStatus("G4LFR02503", status));
  ok1(!status.spacing_833);

  /* wrong data length is rejected */
  ok1(!GTR205::ParseStatus("G4LFR0830", status));
  ok1(!GTR205::ParseStatus("G4LFR083033", status));

  /* out-of-range MHz character is rejected */
  ok1(!GTR205::ParseStatus("Y4LFR08303", status)); /* 137 MHz */

  /* --- checksum verify / round trip ---------------------------- */

  /* append the checksum to the manual's set-active example and
     verify it */
  end = GTR205::FormatSetFrequency(buffer, "00",
                                   RadioFrequency::FromKiloHertz(119100),
                                   'N');
  end = GTR205::AppendChecksum(buffer, end - buffer);
  *end = 0;
  ok1(std::strcmp(buffer, "$PGRMC00G4N059") == 0);
  ok1(GTR205::VerifyChecksum(buffer));

  /* the published SD-Link test vector (8.33 kHz upper limit,
     standby 136.990, station EDDF) */
  ok1(GTR205::VerifyChecksum("$PGRMC16XWN3EDDF1=;"));
  ok1(GTR205::Checksum("16XWN3EDDF1") == 0xDB);

  /* a corrupted checksum is rejected */
  ok1(!GTR205::VerifyChecksum("$PGRMC00G4N058"));

  /* non-PGRMC or truncated sentences are rejected */
  ok1(!GTR205::VerifyChecksum("$GPRMC00G4N09<"));
  ok1(!GTR205::VerifyChecksum("$PGRMC"));
  ok1(!GTR205::VerifyChecksum(""));

  /* frequency round trip across the whole band */
  {
    bool round_trip = true;
    for (unsigned khz = 118000; khz < 137000; khz += 5) {
      RadioFrequency in = RadioFrequency::FromKiloHertz(khz);
      if (!in.IsDefined())
        continue; /* the %25==20 slots are invalid by design */
      GTR205::FormatFrequency(in, m, k, o);
      RadioFrequency out;
      if (!GTR205::ParseFrequency(m, k, o, out) || out != in)
        round_trip = false;
    }
    ok1(round_trip);
  }

  /* invalid 5 kHz slots (% 25 == 20) must not survive a round trip */
  {
    RadioFrequency bad = RadioFrequency::FromKiloHertz(118020);
    ok1(!bad.IsDefined());
  }

  /* --- device driver -------------------------------------------- */

  {
    NullDataHandler handler;
    CapturePort port(handler);
    NullOperationEnvironment env;
    Device *device = gtr205_driver.CreateOnPort(dummy_config, port);
    ok1(device != nullptr);

    NMEAInfo info;
    info.Reset();
    info.clock = TimeStamp{FloatDuration{1}};

    /* a "$PGRMC01" status sentence fills info.settings */
    char line[32];
    std::strcpy(line, "$PGRMC01G4LFR08303");
    char *end = GTR205::AppendChecksum(line, std::strlen(line));
    *end = 0;
    ok1(device->ParseNMEA(line, info));
    ok1(info.settings.has_active_frequency);
    ok1(info.settings.active_frequency ==
        RadioFrequency::FromKiloHertz(119100));
    ok1(info.settings.has_standby_frequency);
    ok1(info.settings.standby_frequency ==
        RadioFrequency::FromKiloHertz(124565));

    /* a corrupted checksum is rejected */
    ok1(!device->ParseNMEA("$PGRMC01G4LFR08303XX", info));

    /* set active frequency: "$PGRMC00" + 119.100 + 'N' + offset 0 */
    port.Clear();
    ok1(device->PutActiveFrequency(RadioFrequency::FromKiloHertz(119100),
                                   nullptr, env));
    ok1(port.GetOutput() == "$PGRMC00G4N059\r\n");

    /* set standby frequency: "$PGRMC01" + 124.565 + '0' + offset 3 */
    port.Clear();
    ok1(device->PutStandbyFrequency(RadioFrequency::FromKiloHertz(124565),
                                     nullptr, env));
    ok1(port.GetOutput() == ExpectedSentence("$PGRMC01LF03"));

    /* with a station name, the extended "15"/"16" ids are used
       (4-char station id + frequency-type char) */
    port.Clear();
    ok1(device->PutActiveFrequency(RadioFrequency::FromKiloHertz(119100),
                                   "EDDF", env));
    ok1(port.GetOutput() == ExpectedSentence("$PGRMC15G4N0EDDF>"));

    port.Clear();
    ok1(device->PutStandbyFrequency(RadioFrequency::FromKiloHertz(124565),
                                     "EDDF", env));
    ok1(port.GetOutput() == ExpectedSentence("$PGRMC16LF03EDDF>"));

    /* station names are truncated to 4 characters and uppercased */
    port.Clear();
    ok1(device->PutStandbyFrequency(RadioFrequency::FromKiloHertz(124565),
                                     "eddfx", env));
    ok1(port.GetOutput() == ExpectedSentence("$PGRMC16LF03EDDF>"));

    /* a name that cannot form a valid identifier (inner space) falls
       back to the bare command */
    port.Clear();
    ok1(device->PutStandbyFrequency(RadioFrequency::FromKiloHertz(124565),
                                     "ED DF", env));
    ok1(port.GetOutput() == ExpectedSentence("$PGRMC01LF03"));

    /* an empty name also uses the bare command */
    port.Clear();
    ok1(device->PutActiveFrequency(RadioFrequency::FromKiloHertz(119100),
                                   "", env));
    ok1(port.GetOutput() == "$PGRMC00G4N059\r\n");

    /* an undefined frequency is rejected and nothing is sent */
    port.Clear();
    ok1(!device->PutActiveFrequency(RadioFrequency::Null(), nullptr, env));
    ok1(port.GetOutput().empty());

    /* swap active/standby: "$PGRMC19F" */
    port.Clear();
    ok1(device->ExchangeRadioFrequencies(env, info));
    ok1(port.GetOutput() == "$PGRMC19F;0\r\n");
    /* optimistic swap of the cached frequencies */
    ok1(info.settings.active_frequency ==
        RadioFrequency::FromKiloHertz(124565));
    ok1(info.settings.standby_frequency ==
        RadioFrequency::FromKiloHertz(119100));
    ok1(info.settings.swap_frequencies);

    delete device;
  }

  return exit_status();
}
