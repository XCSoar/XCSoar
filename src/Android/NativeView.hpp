// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "java/Object.hxx"
#include "java/Class.hxx"
#include "java/String.hxx"

#ifndef NO_SCREEN
#include "ui/dim/Size.hpp"
#endif

#include <cassert>
#include <span>

class Path;
namespace UI { class TopWindow; }

class NativeView {
  Java::GlobalObject obj;

  unsigned width, height;
  char product[20];

  static Java::TrivialClass cls;
  static jfieldID ptr_field;
  static jfieldID textureNonPowerOfTwo_field;
  static jmethodID getSurface_method;
  static jmethodID acquireWakeLock_method;
  static jmethodID setFullScreen_method;
  static jmethodID setRequestedOrientationID;
  static jmethodID loadResourceBitmap_method;
  static jmethodID loadFileBitmap_method;
  static jmethodID bitmapToTexture_method;
  static jmethodID shareText_method;
  static jmethodID shareFiles_method;
  static jmethodID openURL_method;
  static jmethodID openWifiSettings_method;
  static jmethodID openWaypointFile_method;
  static jmethodID getNetState_method;
  static jmethodID getWifiIpAddress_method;
  static jmethodID isAutoRotateEnabled_method;
  static jmethodID getPhysicalOrientation_method;
  static jmethodID getTopGestureClearance_method;
  static jmethodID startMyService_method;
  static jmethodID launchSAFTreePicker_method;
  static jmethodID launchSAFUpdatePicker_method;
  static jmethodID launchSoftwareFilePicker_method;
  static jmethodID reportSize_method;
  static jmethodID scanQRCode_method;

  static Java::TrivialClass clsBitmap;
  static jmethodID createBitmap_method;

  static Java::TrivialClass clsBitmapConfig;
  static jmethodID bitmapConfigValueOf_method;
public:
  /**
   * @see http://developer.android.com/reference/android/R.attr.html#screenOrientation
   */
  enum class ScreenOrientation {
    // API level 1
    UNSPECIFIED = -1,
    LANDSCAPE = 0,
    PORTRAIT = 1,
    USER = 2,
    BEHIND = 3,
    SENSOR = 4,
    NOSENSOR = 5,
    // API level 9
    // see http://developer.android.com/reference/android/content/pm/ActivityInfo.html#SCREEN_ORIENTATION_REVERSE_LANDSCAPE
    REVERSE_LANDSCAPE = 8,
    REVERSE_PORTRAIT = 9,
    // API level 18
    LOCKED = 14,
  };

  static void Initialise(JNIEnv *env);
  static void Deinitialise(JNIEnv *env);

  NativeView(JNIEnv *_env, jobject _obj, unsigned _width, unsigned _height,
             unsigned _display_width, unsigned _display_height,
             unsigned _xdpi, unsigned _ydpi, unsigned _density_dpi,
             jstring _product) noexcept;

  void SetPointer(JNIEnv *env, UI::TopWindow *w) noexcept {
    env->SetLongField(obj, ptr_field, (std::size_t)w);
  }

  [[gnu::pure]]
  static UI::TopWindow *GetPointer(JNIEnv *env, jobject obj) noexcept {
    return (UI::TopWindow *)(void *)env->GetLongField(obj, ptr_field);
  }

#ifndef NO_SCREEN
  PixelSize GetSize() const {
    return { width, height };
  }
#endif

  void SetSize(unsigned _width, unsigned _height) {
    width = _width;
    height = _height;
  }

  const char *GetProduct() {
    return product;
  }

  Java::LocalObject GetSurface(JNIEnv *_env) const noexcept {
    return {_env, _env->CallObjectMethod(obj, getSurface_method)};
  }

  void AcquireWakeLock(JNIEnv *env) const noexcept {
    env->CallVoidMethod(obj, acquireWakeLock_method);
  }

  void SetFullScreen(JNIEnv *env, bool full_screen) const noexcept {
    env->CallVoidMethod(obj, setFullScreen_method, full_screen);
  }

  /**
   * Ask Java to report the current surface size and system insets.
   * Uses the last stored surface size: View.getWidth() is still 0
   * when this is called from the native thread at startup.
   */
  void ReportSize(JNIEnv *env) const noexcept {
    env->CallVoidMethod(obj, reportSize_method,
                        (jint)width, (jint)height);
  }

  bool SetRequestedOrientation(JNIEnv *env, ScreenOrientation so) {
    return env->CallBooleanMethod(obj, setRequestedOrientationID, (jint)so);
  }

  /**
   * Check if the system auto-rotate setting is enabled.
   */
  [[gnu::pure]]
  bool IsAutoRotateEnabled(JNIEnv *env) const noexcept {
    return env->CallBooleanMethod(obj, isAutoRotateEnabled_method);
  }

  /**
   * Return the DisplayOrientation enum value matching the device's
   * current physical orientation (from the latest sensor reading).
   * 0=DEFAULT (unknown), 1=PORTRAIT, 2=LANDSCAPE,
   * 3=REVERSE_PORTRAIT, 4=REVERSE_LANDSCAPE.
   */
  [[gnu::pure]]
  int GetPhysicalOrientation(JNIEnv *env) const noexcept {
    return env->CallIntMethod(obj, getPhysicalOrientation_method);
  }

  /**
   * Pixels of the system swipe-down band that still cover this view.
   * Zero when the view already starts below that band.
   */
  int GetTopGestureClearance(JNIEnv *env) const noexcept {
    return env->CallIntMethod(obj, getTopGestureClearance_method);
  }

  Java::LocalObject LoadResourceBitmap(JNIEnv *env, const char *name) {
    Java::String name2(env, name);
    return {env,
      env->CallObjectMethod(obj, loadResourceBitmap_method, name2.Get())};
  }

  Java::LocalObject LoadFileTiff(JNIEnv *env, Path path);

  Java::LocalObject LoadFileBitmap(JNIEnv *env, Path path);

  bool BitmapToTexture(JNIEnv *env, jobject bmp, bool alpha, jint *result) {
    Java::LocalRef<jintArray> result2{env, env->NewIntArray(5)};

    bool success = env->CallBooleanMethod(obj, bitmapToTexture_method,
                                          bmp, alpha, result2.Get());
    if (success)
      env->GetIntArrayRegion(result2, 0, 5, result);

    return success;
  }

  void SetTexturePowerOfTwo(JNIEnv *env, bool value) {
    env->SetStaticBooleanField(cls, textureNonPowerOfTwo_field, value);
  }

  /**
   * Deliver plain text data to somebody; the user will be asked to
   * pick a recipient.
   */
  void ShareText(JNIEnv *env, const char *text) noexcept;

  /**
   * Share local data-directory files via the Android share sheet.
   * Each path must be absolute under #GetPrimaryDataPath().
   */
  void ShareFiles(JNIEnv *env,
                  std::span<const Path> absolute_paths) noexcept;

  /**
   * Open a URL in the default browser.
   */
  bool OpenURL(JNIEnv *env, const char *url) noexcept;

  /**
   * Open Android Wi-Fi settings or connectivity controls.
   */
  bool OpenWifiSettings(JNIEnv *env) noexcept;

  void OpenWaypointFile(JNIEnv *env, unsigned id, const char *filename) {
    env->CallVoidMethod(obj, openWaypointFile_method, id,
                        Java::String(env, filename).Get());
  }

  [[gnu::pure]]
  int GetNetState(JNIEnv *env) const noexcept {
    return env->CallIntMethod(obj, getNetState_method);
  }

  /**
   * Retrieve the current Wi-Fi IP address.
   * @return true if an address was copied to the buffer
   */
  bool GetWifiIpAddress(JNIEnv *env, char *buffer,
                        size_t max_size) const noexcept;

  /**
   * Start the foreground service (only in fly mode).
   */
  void StartMyService(JNIEnv *env) const noexcept {
    env->CallVoidMethod(obj, startMyService_method);
  }

  /**
   * Launch the SAF document-tree picker for a given volume UUID.
   */
  void LaunchSAFTreePicker(JNIEnv *env, const char *volume_uuid) const noexcept;

  /**
   * Let the pilot choose the folder XCSoar installs updates from.
   * Returns at once; the activity calls onSoftwareFolderChosen()
   * when the pilot has chosen one.
   */
  void LaunchSAFUpdatePicker(JNIEnv *env) const noexcept {
    env->CallVoidMethod(obj, launchSAFUpdatePicker_method);
  }

  /**
   * Let the pilot pick an APK to install.  Returns at once; the
   * activity calls onSoftwareFileChosen() when the pilot has picked
   * one.
   */
  void LaunchSoftwareFilePicker(JNIEnv *env) const noexcept {
    env->CallVoidMethod(obj, launchSoftwareFilePicker_method);
  }

  /**
   * Open the camera to scan a task QR code.  The scanner Activity
   * delivers its result on its own, via ReceiveTaskQRCode().
   */
  void ScanQRCode(JNIEnv *env) const noexcept {
    env->CallVoidMethod(obj, scanQRCode_method);
  }
};
