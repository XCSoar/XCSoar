// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ApkInstaller.hpp"
#include "Context.hpp"
#include "java/Class.hxx"
#include "java/Env.hxx"
#include "java/Exception.hxx"
#include "java/String.hxx"
#include "system/Path.hpp"

namespace ApkInstaller {

static Java::TrivialClass cls;
static jmethodID isReleaseBuild_method, getVersionName_method,
  install_method;

void
Initialise(JNIEnv *env) noexcept
{
  cls.Find(env, "org/xcsoar/ApkInstaller");

  isReleaseBuild_method =
    env->GetStaticMethodID(cls, "isReleaseBuild",
                           "(Landroid/content/Context;)Z");
  getVersionName_method =
    env->GetStaticMethodID(cls, "getVersionName",
                           "(Landroid/content/Context;Ljava/lang/String;)"
                           "Ljava/lang/String;");
  install_method =
    env->GetStaticMethodID(cls, "install",
                           "(Landroid/content/Context;Ljava/lang/String;)V");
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

std::string
GetVersionName(JNIEnv *env, Context &context, Path apk)
{
  const Java::String path{env, apk.c_str()};
  const auto name = Java::CallStaticObjectMethodRethrow(
    env, cls, getVersionName_method, context.Get(), path.Get());
  return Java::String::ToString(env, static_cast<jstring>(name.Get()));
}

void
Install(JNIEnv *env, Context &context, Path apk)
{
  const Java::String path{env, apk.c_str()};
  env->CallStaticVoidMethod(cls, install_method, context.Get(), path.Get());
  Java::RethrowException(env);
}

} // namespace ApkInstaller
