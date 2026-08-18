// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <cstdint>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

class Args;

namespace CommandLine {

  /**
   * If Auto, @ref HasTouchScreen follows device detection.  Force/Disable
   * come from the @c -touchscreen and @c -notouchscreen switches; if both
   * are given, the last one wins.
   */
  enum class TouchInput : uint8_t { Auto, Force, Disable };
  inline TouchInput touch_input = TouchInput::Auto;

  /**
   * Apply the command-line @ref touch_input override to a hardware
   * detection value.
   */
  inline bool
  ApplyTouchInputOverride(bool from_hardware) noexcept
  {
    switch (touch_input) {
    case TouchInput::Force:
      return true;
    case TouchInput::Disable:
      return false;
    case TouchInput::Auto:
    default:
      return from_hardware;
    }
  }

  extern unsigned width, height;

  /**
   * True if the user passed @c -WIDTHxHEIGHT, @c -portrait,
   * @c -square or @c -small.  Used by DRM/KMS to pick a connector
   * mode instead of the preferred native resolution.
   */
  extern bool size_specified;

#ifdef KOBO
  static constexpr bool full_screen = false;
#elif defined(ENABLE_SDL) || defined(USE_X11)
#define HAVE_CMDLINE_FULLSCREEN
  extern bool full_screen;
#else
  static constexpr bool full_screen = false;
#endif

/* Linux includes Android.  The -replay option itself stays off Android,
   which has no command line; an opened IGC sets replay_path instead. */
#if defined(__linux__) || (defined(__APPLE__) && !TARGET_OS_IPHONE)
#define HAVE_REPLAY_PATH
  extern const char *replay_path;
  /** Initial rate for a file replay. 6 unless @c -replay-speed= says otherwise. */
  extern double replay_time_scale;
  void StartReplay() noexcept;
#ifndef ANDROID
#define HAVE_CMDLINE_REPLAY
#endif
#endif

/**
 * Multi-line option text for Args (printed by UsageError on stderr);
 * begins with a newline.
 */
[[nodiscard]] const char *
OptionSummary() noexcept;

/**
 * Print full option summary to standard output (--help), then the caller
 * should exit successfully.
 */
void
PrintHelp() noexcept;

/**
 * Reads and parses arguments/options from the command line
 * @param CommandLine command line argument string
 */
  void Parse(Args &args);

/**
 * Apply a pending @c -profile= value after the data path is known
 * (@c -datapath= and/or InitialiseDataPath()).  Basename profiles are
 * resolved under the primary data path / @c profiles/.
 */
  void ApplyPendingProfile() noexcept;
}
