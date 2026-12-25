// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "CommandLine.hpp"
#include "Profile/Profile.hpp"
#include "Repository/FileType.hpp"
#include "system/Args.hpp"
#include "system/ConvertPathName.hpp"
#include "Hardware/DisplayDPI.hpp"
#include "Simulator.hpp"
#include "LocalPath.hpp"
#include "util/StringCompare.hxx"
#include "util/StringAPI.hxx"
#include "util/NumberParser.hpp"
#include "Asset.hpp"
#include "ProductName.hpp"
#include "Version.hpp"
#include "system/StandardVersion.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h> /* for AllocConsole() and AttachConsole() */
#endif

namespace CommandLine {
  unsigned width = IsKobo() ? 600 : 640;
  unsigned height = IsKobo() ? 800 : 480;

#ifdef HAVE_CMDLINE_FULLSCREEN
  bool full_screen = false;
#endif

#ifdef HAVE_REPLAY_PATH
  const char *replay_path;
  double replay_time_scale = 6;
#endif
}

/**
 * The options that name a file, applied in ApplyPendingProfile(): so
 * a basename is joined to -datapath= even when it comes first on the
 * command line (#848).
 */
static struct {
  const char *option;
  FileType type;
  AllocatedPath pending = nullptr;
} file_options[] = {
  {"-profile=", FileType::PROFILE},
  {"-pilot=", FileType::PILOT},
  {"-region=", FileType::REGION},
  {"-device=", FileType::DEVICE},
  {"-plane=", FileType::PLANE},
};

/** Option list for Args::UsageError (stderr); leading newline continues Usage:. */
static const char option_summary[] =
  "\n"
  "  -h, --help          display this help on standard output and exit\n"
  "  -version, --version display version on standard output and exit\n"
  "  -datapath=PATH      path to " PRODUCT_NAME_A " data files\n"
#ifdef SIMULATOR_AVAILABLE
  "  -simulator          bypass startup-screen, use simulator mode directly\n"
  "  -fly                bypass startup-screen, use fly mode directly\n"
#endif
  "  -profile=FNAME      load profile from file FNAME\n"
  "  -pilot=FNAME        use pilot file FNAME\n"
  "  -region=FNAME       use region file FNAME\n"
  "  -device=FNAME       use device file FNAME\n"
  "  -plane=FNAME        use plane file FNAME\n"
  "  -WIDTHxHEIGHT       use screen resolution WIDTH x HEIGHT\n"
  "  -portrait           use a 480x640 screen resolution\n"
  "  -square             use a 480x480 screen resolution\n"
  "  -small              use a 320x240 screen resolution\n"
#if !defined(ANDROID)
  "  -dpi=DPI            force DPI for pixel density\n"
  "  -dpi=XDPIxYDPI      force XDPI and YDPI for pixel density\n"
  "  -touchscreen        use touch UI (larger controls); overrides detection\n"
  "  -notouchscreen      use non-touch UI; overrides touch detection\n"
#endif
#ifdef HAVE_CMDLINE_FULLSCREEN
  "  -fullscreen         full-screen mode\n"
#endif
#ifdef HAVE_CMDLINE_RESIZABLE
  "  -resizable          resizable window\n"
#endif
#ifdef HAVE_CMDLINE_REPLAY
  "  -replay=PATH        replay an IGC or NMEA log at PATH, at 6x\n"
  "  -replay-speed=N     replay rate, 0 pauses, 1 is real time\n"
#endif
#ifdef _WIN32
  "  -console            open debug output console\n"
#endif
  ;

const char *
CommandLine::OptionSummary() noexcept
{
  return option_summary;
}

#ifndef _WIN32
static void AttachOutputConsole() noexcept {}
#else
/**
 * GUI builds have no console. Attach the parent one so --help and
 * --version are visible. Leave redirected stdout (a file or pipe) alone.
 */
static void
AttachOutputConsole() noexcept
{
  HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
  if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
    const DWORD type = GetFileType(handle);
    DWORD mode;
    if (type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE ||
        (type == FILE_TYPE_CHAR && GetConsoleMode(handle, &mode)))
      return;
  }

  if (!AttachConsole(ATTACH_PARENT_PROCESS))
    return;

  if (std::freopen("CONOUT$", "w", stdout) == nullptr)
    return;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
}
#endif

void
CommandLine::PrintHelp() noexcept
{
  AttachOutputConsole();

  std::printf("Usage: %s [OPTION]...\n\n"
              "Options:\n",
              PRODUCT_NAME_LC);
  /* skip leading newline from option_summary */
  std::fputs(option_summary + 1, stdout);
  std::printf("\nReport bugs to: <%s>\n"
              "%s home page: <%s>\n",
              PRODUCT_BUGS_URL, PRODUCT_NAME, PRODUCT_WEB_SITE_URL);
}

/**
 * Remember the file that one of #file_options names.
 *
 * @return false if @p s is none of them
 */
static bool
ParseFileOption(Args &args, const char *s)
{
  for (auto &i : file_options) {
    const char *value = StringAfterPrefix(s, i.option);
    if (value == nullptr)
      continue;

    if (StringIsEmpty(value))
      args.UsageError();

    PathName convert(value);
    i.pending = AllocatedPath(Path(convert));
    return true;
  }

  return false;
}

void
CommandLine::Parse(Args &args)
{
  while (!args.IsEmpty()) {
    const char *s = args.GetNext();

    if (*s != '-') {
#ifdef _WIN32
      continue;
#else
      args.UsageError();
#endif
    }

    // Also accept "--" prefix for arguments. Usually used on UNIX for long options
    if (s[1] == '-')
      s++;

    if (StringIsEqual(s, "-h") || StringIsEqual(s, "-help")) {
      PrintHelp();
      exit(EXIT_SUCCESS);
    }

    if (ParseFileOption(args, s))
      continue;

    if (StringIsEqual(s, "-version")) {
      AttachOutputConsole();
      PrintStandardVersion(PRODUCT_NAME_LC, XCSoar_VersionString);
      exit(EXIT_SUCCESS);
    }

    if (StringIsEqual(s, "-datapath=", 10)) {
      s += 10;
      PathName convert(s);
      SetSingleDataPath(convert);
      continue;
    }

#ifdef HAVE_CMDLINE_REPLAY
    if (StringIsEqual(s, "-replay=", 8)) {
      replay_path = s + 8;
      continue;
    }

    if (StringIsEqual(s, "-replay-speed=", 14)) {
      s += 14;
      char *end = nullptr;
      const double scale = ParseDouble(s, &end);
      if (end == s || *end != '\0' ||
          !std::isfinite(scale) || scale < 0)
        args.UsageError();
      replay_time_scale = scale;
      continue;
    }
#endif

#ifdef SIMULATOR_AVAILABLE
    if (StringIsEqual(s, "-simulator")) {
      global_simulator_flag = true;
      sim_set_in_cmd_line_flag = true;
      continue;
    }

    if (StringIsEqual(s, "-fly")) {
      global_simulator_flag = false;
      sim_set_in_cmd_line_flag = true;
      continue;
    }
#endif

    if (isdigit(s[1])) {
      char *p;
      width = ParseUnsigned(s + 1, &p);
      if (*p != 'x' && *p != 'X')
        args.UsageError();
      s = p;
      height = ParseUnsigned(s + 1, &p);
      if (*p != '\0')
        args.UsageError();
      continue;
    }

    if (StringIsEqual(s, "-portrait")) {
      width = 480;
      height = 640;
      continue;
    }

    if (StringIsEqual(s, "-square")) {
      width = 480;
      height = 480;
      continue;
    }

    if (StringIsEqual(s, "-small")) {
      width = 320;
      height = 240;
      continue;
    }

    if (StringIsEqual(s, "-touchscreen")) {
      touch_input = TouchInput::Force;
      continue;
    }

    if (StringIsEqual(s, "-notouchscreen")) {
      touch_input = TouchInput::Disable;
      continue;
    }

#ifdef HAVE_CMDLINE_FULLSCREEN
    if (StringIsEqual(s, "-fullscreen")) {
      full_screen = true;
      continue;
    }
#endif

#ifdef _WIN32
    if (StringIsEqual(s, "-console")) {
      AllocConsole();
      freopen("CONOUT$", "wb", stdout);
      continue;
    }
#endif

#if !defined(ANDROID)
    if (StringIsEqual(s, "-dpi=", 5)) {
      unsigned x_dpi, y_dpi;
      char *p;
      x_dpi = ParseUnsigned(s + 5, &p);
      if (*p == 'x' || *p == 'X') {
        s = p;
        y_dpi = ParseUnsigned(s + 1, &p);
      } else
        y_dpi = x_dpi;
      if (*p != '\0')
        args.UsageError();

      if (x_dpi < 32 || x_dpi > 512 || y_dpi < 32 || y_dpi > 512)
        args.UsageError();

      Display::SetForcedDPI(x_dpi, y_dpi);
      continue;
    }
#endif

#ifdef __APPLE__
    if (StringStartsWith(s, "-psn"))
      /* The OS X launcher always supplies some process number argument.
         Just ignore it. */
      continue;
#endif

#ifndef _WIN32
    /* unknown option */
    args.UsageError();
#endif
  }

  if (width < 240 || width > 4096 ||
      height < 240 || height > 4096)
    args.UsageError();
}

void
CommandLine::ApplyPendingProfile() noexcept
{
  /* the profile first: it comes first in file_options */
  for (auto &i : file_options) {
    if (i.pending == nullptr)
      continue;

    if (i.type == FileType::PROFILE)
      Profile::SetFiles(i.pending);
    else
      Profile::SetStoreFile(i.type,
                            Profile::ResolveFileName(i.pending, i.type));
    i.pending = nullptr;
  }
}
