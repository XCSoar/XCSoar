// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <jni.h>

#include <string>

class Context;
class Path;

/**
 * Updating the XCSoar APK published on xcsoar.org; the Java side is
 * android/src/ApkInstaller.java.
 */
namespace ApkInstaller {

/**
 * Global initialisation.  Looks up the methods of the ApkInstaller
 * Java class.
 */
void
Initialise(JNIEnv *env) noexcept;

void
Deinitialise(JNIEnv *env) noexcept;

/**
 * Is this XCSoar the APK published on xcsoar.org, i.e. signed with
 * the XCSoar release key?  Play and F-Droid builds are not; their
 * store updates them.
 *
 * Throws on error.
 */
bool
IsReleaseBuild(JNIEnv *env, Context &context);

/**
 * Check the APK at @a apk: it must be this app, signed with the same
 * certificates, with a higher version code.  Android would refuse
 * anything else after the pilot confirmed it.
 *
 * Throws (with the reason) on error.
 *
 * @return its version name
 */
std::string
GetVersionName(JNIEnv *env, Context &context, Path apk);

/**
 * Hand the APK at @a apk to Android's PackageInstaller, which asks
 * the pilot and then replaces XCSoar.  The file may be deleted when
 * this returns.
 *
 * Throws on error.
 */
void
Install(JNIEnv *env, Context &context, Path apk);

} // namespace ApkInstaller
