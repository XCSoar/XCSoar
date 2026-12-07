// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Update/AppImage/AppImage.hpp"
#include "Update/ApkFileName.hpp"
#include "TestUtil.hpp"

static bool
Is(const char *name, VersionNumber expected)
{
  const auto version = ParseAppImageFileName(name, "x86_64");
  return version && *version == expected;
}

static bool
IsNot(const char *name)
{
  return !ParseAppImageFileName(name, "x86_64");
}

int
main()
{
  plan_tests(11 + 5);

  ok1(Is("XCSoar-7.48-x86_64.AppImage", {7, 48}));
  ok1(Is("XCSoar-7.48.1-x86_64.AppImage", {7, 48, 1}));

  ok1(IsNot("XCSoar-7.48-aarch64.AppImage"));
  ok1(IsNot("XCSoar-7.48-armhf.AppImage"));
  ok1(IsNot("XCSoar-7.48x86_64.AppImage"));
  ok1(IsNot("XCSoar--x86_64.AppImage"));
  ok1(IsNot("XCSoar-x86_64.AppImage"));
  ok1(IsNot("XCSoar-7.48-x86_64.AppImage.part"));
  ok1(IsNot("xcsoar-7.48-x86_64.AppImage"));
  ok1(IsNot("XCSoar-7.4a-x86_64.AppImage"));
  ok1(IsNot("XCSoar.AppImage"));

  /* the Android APK has no architecture in its name */
  ok1(ParseApkFileName("XCSoar-7.48.apk") == VersionNumber(7, 48));
  ok1(ParseApkFileName("XCSoar-7.48.1.apk") == VersionNumber(7, 48, 1));
  ok1(!ParseApkFileName("XCSoar.apk"));
  ok1(!ParseApkFileName("XCSoar-7.48.apk.part"));
  ok1(!ParseApkFileName("XCSoar-debug.apk"));

  return exit_status();
}
