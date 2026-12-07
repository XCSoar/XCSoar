// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "util/StringCompare.hxx"
#include "system/Path.hpp"
#include "ui/canvas/custom/LibTiff.hpp"
#include "ui/canvas/custom/UncompressedImage.hpp"
#include "NativeView.hpp"
#include "Hardware/DisplayDPI.hpp"
#include "LogFile.hpp"
#include "LocalPath.hpp"
#include "java/Class.hxx"

#include <vector>

Java::TrivialClass NativeView::cls;
jfieldID NativeView::ptr_field;
jfieldID NativeView::textureNonPowerOfTwo_field;
jmethodID NativeView::getSurface_method;
jmethodID NativeView::acquireWakeLock_method;
jmethodID NativeView::setFullScreen_method;
jmethodID NativeView::setRequestedOrientationID;
jmethodID NativeView::loadResourceBitmap_method;
jmethodID NativeView::loadFileBitmap_method;
jmethodID NativeView::bitmapToTexture_method;
jmethodID NativeView::shareText_method;
jmethodID NativeView::shareFiles_method;
jmethodID NativeView::openURL_method;
jmethodID NativeView::openWifiSettings_method;
jmethodID NativeView::openWaypointFile_method;
jmethodID NativeView::getNetState_method;
jmethodID NativeView::getWifiIpAddress_method;
jmethodID NativeView::isAutoRotateEnabled_method;
jmethodID NativeView::getPhysicalOrientation_method;
jmethodID NativeView::getTopGestureClearance_method;
jmethodID NativeView::startMyService_method;
jmethodID NativeView::launchSAFTreePicker_method;
jmethodID NativeView::launchSAFUpdatePicker_method;
jmethodID NativeView::launchSoftwareFilePicker_method;
jmethodID NativeView::reportSize_method;
jmethodID NativeView::scanQRCode_method;

Java::TrivialClass NativeView::clsBitmap;
jmethodID NativeView::createBitmap_method;

Java::TrivialClass NativeView::clsBitmapConfig;
jmethodID NativeView::bitmapConfigValueOf_method;

void
NativeView::Initialise(JNIEnv *env)
{
  cls.Find(env, "org/xcsoar/NativeView");

  ptr_field = env->GetFieldID(cls, "ptr", "J");
  textureNonPowerOfTwo_field =
    env->GetStaticFieldID(cls, "textureNonPowerOfTwo", "Z");
  getSurface_method = env->GetMethodID(cls, "getSurface", "()Landroid/view/Surface;");

  acquireWakeLock_method = env->GetMethodID(cls, "acquireWakeLock", "()V");

  setFullScreen_method =
    env->GetMethodID(cls, "setFullScreen", "(Z)V");

  setRequestedOrientationID =
    env->GetMethodID(cls, "setRequestedOrientation", "(I)Z");

  loadResourceBitmap_method = env->GetMethodID(cls, "loadResourceBitmap",
                                               "(Ljava/lang/String;)Landroid/graphics/Bitmap;");
  loadFileBitmap_method = env->GetMethodID(cls, "loadFileBitmap",
                                           "(Ljava/lang/String;)Landroid/graphics/Bitmap;");
  bitmapToTexture_method = env->GetMethodID(cls, "bitmapToTexture",
                                            "(Landroid/graphics/Bitmap;Z[I)Z");

  shareText_method = env->GetMethodID(cls, "shareText",
                                          "(Ljava/lang/String;)V");
  shareFiles_method = env->GetMethodID(cls, "shareFiles",
                                       "([Ljava/lang/String;)V");

  openURL_method = env->GetMethodID(cls, "openURL",
                                    "(Ljava/lang/String;)Z");

  openWifiSettings_method = env->GetMethodID(cls, "openWifiSettings",
                                             "()Z");

  openWaypointFile_method =
    env->GetMethodID(cls, "openWaypointFile",
                     "(ILjava/lang/String;)V");

  getNetState_method = env->GetMethodID(cls, "getNetState", "()I");

  getWifiIpAddress_method = env->GetMethodID(cls, "getWifiIpAddress",
                                             "()Ljava/lang/String;");

  isAutoRotateEnabled_method =
    env->GetMethodID(cls, "isAutoRotateEnabled", "()Z");

  getPhysicalOrientation_method =
    env->GetMethodID(cls, "getPhysicalOrientation", "()I");

  getTopGestureClearance_method =
    env->GetMethodID(cls, "getTopGestureClearance", "()I");

  startMyService_method =
    env->GetMethodID(cls, "startMyService", "()V");

  launchSAFTreePicker_method =
    env->GetMethodID(cls, "launchSAFTreePicker",
                     "(Ljava/lang/String;)V");

  launchSAFUpdatePicker_method =
    env->GetMethodID(cls, "launchSAFUpdatePicker", "()V");

  launchSoftwareFilePicker_method =
    env->GetMethodID(cls, "launchSoftwareFilePicker", "()V");

  reportSize_method = env->GetMethodID(cls, "reportSize", "(II)V");

  scanQRCode_method = env->GetMethodID(cls, "scanQRCode", "()V");

  clsBitmap.Find(env, "android/graphics/Bitmap");
  createBitmap_method = env->GetStaticMethodID(
    clsBitmap, "createBitmap",
    "([IIILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");

  clsBitmapConfig.Find(env, "android/graphics/Bitmap$Config");
  bitmapConfigValueOf_method = env->GetStaticMethodID(
    clsBitmapConfig, "valueOf", "(Ljava/lang/String;)Landroid/graphics/Bitmap$Config;");
}

void
NativeView::Deinitialise(JNIEnv *env)
{
  clsBitmapConfig.Clear(env);
  clsBitmap.Clear(env);
  cls.Clear(env);
}

NativeView::NativeView(JNIEnv *env, jobject _obj,
                       unsigned _width, unsigned _height,
                       unsigned _display_width, unsigned _display_height,
                       unsigned _xdpi, unsigned _ydpi, unsigned _density_dpi,
                       jstring _product) noexcept
  :obj(env, _obj),
   width(_width), height(_height)
{
  Java::String::CopyTo(env, _product, product, sizeof(product));

  /* xdpi/ydpi belong to the real display, not the surface.  A rotated
     or multi-window surface can disagree with that pixel grid. */
  const PixelSize display_size{_display_width, _display_height};
  const auto sanitized = Display::SanitizeDisplayDpi(display_size,
                                                     {_xdpi, _ydpi},
                                                     _density_dpi);
  const auto dpi = sanitized.dpi;
  if (dpi.x != _xdpi || dpi.y != _ydpi)
    LogFmt("Corrected display DPI {}x{} (density {}) -> {}x{}",
           _xdpi, _ydpi, _density_dpi, dpi.x, dpi.y);
  else if (_density_dpi != 0 &&
           (dpi.x != _density_dpi || dpi.y != _density_dpi))
    /* A kept measurement still has to show up next to the density. */
    LogFmt("Display DPI {}x{} (density {})",
           dpi.x, dpi.y, _density_dpi);

  /* setTextSize() is already framebuffer pixels from this DPI.
     Scaling the em or adding letter-spacing from the OEM axes
     stretches the run and changes bold and regular by different
     ratios.  Type uses the density when geometry kept the
     measurement, so map labels stay the size they had. */
  Display::ProvideDPI(dpi.x, dpi.y,
                      sanitized.font.x, sanitized.font.y);
}

static void
ConvertABGRToARGB(UncompressedImage &image)
{
  // TODO: Get rid of the const_cast! Maybe move this to UncompressedImage?
  uint8_t *data = static_cast<uint8_t *>(const_cast<void *>(image.GetData()));
  const uint8_t *data_end = data + image.GetWidth() * image.GetHeight() * 4;
  for (uint8_t *p = data; p != data_end; p +=4) {
    std::swap(p[0], p[2]);
  }
}

Java::LocalObject
NativeView::LoadFileTiff(JNIEnv *env, Path path)
{
  UncompressedImage image = LoadTiff(path);

  // create a Bitmap.Config enum
  Java::String config_name(env, "ARGB_8888");
  Java::LocalObject bitmap_config{env,
    env->CallStaticObjectMethod(clsBitmapConfig, bitmapConfigValueOf_method,
                                config_name.Get())};

  // convert ABGR to ARGB
  // TODO: I am not sure if this conversion depends on endianess. So
  //       it might be wrong for Intel CPUs?!
  ConvertABGRToARGB(image);

  // create int array
  unsigned size = image.GetWidth() * image.GetHeight();
  Java::LocalRef<jintArray> intArray{env, env->NewIntArray(size)};
  env->SetIntArrayRegion(intArray, 0, size, static_cast<const jint*>(image.GetData()));

  // call Bitmap.createBitmap()
  return {env,
    env->CallStaticObjectMethod(clsBitmap, createBitmap_method,
                                intArray.Get(),
                                image.GetWidth(), image.GetHeight(),
                                bitmap_config.Get())};
}

Java::LocalObject
NativeView::LoadFileBitmap(JNIEnv *env, Path path)
{
  Java::String path2(env, path.c_str());
  return {env, env->CallObjectMethod(obj, loadFileBitmap_method, path2.Get())};
}

void
NativeView::ShareText(JNIEnv *env, const char *text) noexcept
{
  env->CallVoidMethod(obj, shareText_method,
                      Java::String{env, text}.Get());
}

void
NativeView::ShareFiles(JNIEnv *env,
                       std::span<const Path> absolute_paths) noexcept
{
  if (absolute_paths.empty())
    return;

  std::vector<const char *> relatives;
  relatives.reserve(absolute_paths.size());
  for (const Path path : absolute_paths) {
    if (path == nullptr)
      continue;
    const Path relative = RelativePath(path);
    if (relative == nullptr)
      continue;
    relatives.push_back(relative.c_str());
  }

  if (relatives.empty())
    return;

  const Java::Class string_class{env, "java/lang/String"};
  const auto array =
    env->NewObjectArray(jsize(relatives.size()), string_class, nullptr);
  if (array == nullptr)
    return;

  for (jsize i = 0; i < jsize(relatives.size()); ++i) {
    Java::String rel{env, relatives[std::size_t(i)]};
    env->SetObjectArrayElement(array, i, rel.Get());
  }

  env->CallVoidMethod(obj, shareFiles_method, array);
}

bool
NativeView::OpenURL(JNIEnv *env, const char *url) noexcept
{
  return env->CallBooleanMethod(obj, openURL_method,
                                Java::String{env, url}.Get());
}

bool
NativeView::OpenWifiSettings(JNIEnv *env) noexcept
{
  return env->CallBooleanMethod(obj, openWifiSettings_method);
}

bool
NativeView::GetWifiIpAddress(JNIEnv *env, char *buffer,
                             size_t max_size) const noexcept
{
  const auto string = (jstring)env->CallObjectMethod(obj, getWifiIpAddress_method);
  if (string == nullptr)
    return false;

  const bool success = Java::String::CopyTo(env, string, buffer, max_size) != nullptr;
  env->DeleteLocalRef(string);
  return success;
}

void
NativeView::LaunchSAFTreePicker(JNIEnv *env,
                                const char *volume_uuid) const noexcept
{
  env->CallVoidMethod(obj, launchSAFTreePicker_method,
                      Java::String{env, volume_uuid}.Get());
}
