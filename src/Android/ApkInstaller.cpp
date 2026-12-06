// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ApkInstaller.hpp"
#include "Context.hpp"
#include "java/Class.hxx"
#include "java/Exception.hxx"

namespace ApkInstaller {

static Java::TrivialClass cls;
static jmethodID isReleaseBuild_method;

void
Initialise(JNIEnv *env) noexcept
{
  cls.Find(env, "org/xcsoar/ApkInstaller");

  isReleaseBuild_method =
    env->GetStaticMethodID(cls, "isReleaseBuild",
                           "(Landroid/content/Context;)Z");
}

void
Deinitialise(JNIEnv *env) noexcept
{
  cls.Clear(env);
}

bool
IsReleaseBuild(JNIEnv *env, Context &context)
{
  const bool result =
    env->CallStaticBooleanMethod(cls, isReleaseBuild_method, context.Get());
  Java::RethrowException(env);
  return result;
}

} // namespace ApkInstaller
