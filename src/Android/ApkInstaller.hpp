// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <jni.h>

class Context;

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

} // namespace ApkInstaller
