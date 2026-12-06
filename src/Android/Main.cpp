// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Main.hpp"
#include "Task/ReceiveTask.hpp"
#include "Environment.hpp"
#include "Components.hpp"
#include "Context.hpp"
#include "NativeView.hpp"
#include "Bitmap.hpp"
#include "SoundUtil.hpp"
#include "Vibrator.hpp"
#include "InternalSensors.hpp"
#include "GliderLink.hpp"
#include "Sensor.hpp"
#include "SystemGesture.hpp"
#include "PortBridge.hpp"
#include "BluetoothHelper.hpp"
#include "UsbSerialHelper.hpp"
#include "NativeDetectDeviceListener.hpp"
#include "NativePortListener.hpp"
#include "NativeInputListener.hpp"
#include "NativeSensorListener.hpp"
#include "TextUtil.hpp"
#include "TextEntryDialog.hpp"
#include "CertificateUtil.hpp"
#ifdef HAVE_UPDATE_CHECK
#include "ApkInstaller.hpp"
#endif
#include "Product.hpp"
#include "Language/Language.hpp"
#include "Language/LanguageGlue.hpp"
#include "LocalPath.hpp"
#include "LogFile.hpp"
#include "Version.hpp"
#include "Screen/Debug.hpp"
#include "Look/GlobalFonts.hpp"
#include "ui/window/Init.hpp"
#include "ui/display/Display.hpp"
#include "ui/event/Globals.hpp"
#include "ui/event/Queue.hpp"
#include "Dialogs/Message.hpp"
#include "Profile/Profile.hpp"
#include "MainWindow.hpp"
#include "Startup.hpp"
#include "Interface.hpp"
#include "CommandLine.hpp"
#include "ui/event/Notify.hpp"
#include "util/StringUtil.hpp"
#include "java/Global.hxx"
#include "java/File.hxx"
#include "java/InputStream.hxx"
#include "java/URL.hxx"
#include "java/Closeable.hxx"
#include "util/Compiler.h"
#include "org_xcsoar_NativeView.h"
#include "Simulator.hpp"
#include "util/StringAPI.hxx"
#include "io/async/GlobalAsioThread.hpp"
#include "io/async/AsioThread.hpp"
#include "net/http/Init.hpp"
#include "thread/Debug.hpp"
#include "util/Exception.hxx"
#include "util/ScopeExit.hxx"
#include "GlobalSettings.hpp"
#include "Hardware/DisplayDPI.hpp"

#include "IOIOHelper.hpp"
#include "BMP085Device.hpp"
#include "I2CbaroDevice.hpp"
#include "NunchuckDevice.hpp"
#include "VoltageDevice.hpp"
#include "SAFHelper.hpp"
#include "Storage/android/SAFOutputStream.hpp"

#include <algorithm>
#include <cassert>
#include <mutex>

#include <stdlib.h>

using namespace UI;

Context *context;

NativeView *native_view;

int
Android::GetTopGestureClearance() noexcept
{
  if (native_view == nullptr)
    return 0;

  return native_view->GetTopGestureClearance(Java::GetEnv());
}

Vibrator *vibrator;

BluetoothHelper *bluetooth_helper;
UsbSerialHelper *usb_serial_helper;
IOIOHelper *ioio_helper;
SAFHelper *saf_helper;

/**
 * This mutex protects shutdown against other JNI calls, to avoid
 * races between shutdown (destruction of MainWindow and NativeView)
 * and new events being received on the Android main thread.
 */
static Mutex shutdown_mutex;

static void
InitNative(JNIEnv *env) noexcept
{
  Java::Init(env);
  Java::Object::Initialise(env);
  Java::File::Initialise(env);
  Java::InputStream::Initialise(env);
  Java::InitialiseCloseable(env);
  Java::URL::Initialise(env);
  Java::URLConnection::Initialise(env);

  NativeView::Initialise(env);
  Context::Initialise(env);
  Environment::Initialise(env);
  AndroidBitmap::Initialise(env);
  NativeSensorListener::Initialise(env);
  InternalSensors::Initialise(env);
  GliderLink::Initialise(env);
  NativePortListener::Initialise(env);
  NativeInputListener::Initialise(env);
  AndroidSensor::Initialise(env);
  PortBridge::Initialise(env);

  NativeDetectDeviceListener::Initialise(env);
  BMP085Device::Initialise(env);
  I2CbaroDevice::Initialise(env);
  NunchuckDevice::Initialise(env);
  VoltageDevice::Initialise(env);
  AndroidTextEntryDialog::Initialise(env);
  CertificateUtil::Initialise(env);
#ifdef HAVE_UPDATE_CHECK
  ApkInstaller::Initialise(env);
#endif

  SAFHelper::Initialise(env);
  SAFOutputStream::Initialise(env);
}

gcc_visibility_default
void
Java_org_xcsoar_NativeView_initNative(JNIEnv *env, [[maybe_unused]] jclass cls)
{
  static std::once_flag init_native_flag;

  std::call_once(init_native_flag, InitNative, env);
}

gcc_visibility_default
void
Java_org_xcsoar_NativeView_deinitNative(JNIEnv *env,
                                        [[maybe_unused]] jclass cls)
{
  SAFHelper::Deinitialise(env);
  AndroidTextEntryDialog::Deinitialise(env);
  CertificateUtil::Deinitialise(env);
#ifdef HAVE_UPDATE_CHECK
  ApkInstaller::Deinitialise(env);
#endif
  BMP085Device::Deinitialise(env);
  I2CbaroDevice::Deinitialise(env);
  NunchuckDevice::Deinitialise(env);
  VoltageDevice::Deinitialise(env);
  IOIOHelper::Deinitialise(env);
  NativeDetectDeviceListener::Deinitialise(env);
  UsbSerialHelper::Deinitialise(env);
  BluetoothHelper::Deinitialise(env);
  NativeInputListener::Deinitialise(env);
  NativePortListener::Deinitialise(env);
  InternalSensors::Deinitialise(env);
  NativeSensorListener::Deinitialise(env);
  GliderLink::Deinitialise(env);
  AndroidBitmap::Deinitialise(env);
  Environment::Deinitialise(env);
  Context::Deinitialise(env);
  NativeView::Deinitialise(env);
  Java::URL::Deinitialise(env);
}

gcc_visibility_default
void
Java_org_xcsoar_NativeView_onConfigurationChangedNative([[maybe_unused]] JNIEnv *env,
                                                        [[maybe_unused]] jclass cls,
                                                        jboolean night_mode)
{
  if (night_mode == GlobalSettings::dark_mode)
    // no change
    return;

  GlobalSettings::dark_mode = night_mode;

  const std::scoped_lock shutdown_lock{shutdown_mutex};

  if (event_queue == nullptr)
    return;

  event_queue->Purge(UI::Event::LOOK);
  event_queue->Inject(UI::Event::LOOK);
}

gcc_visibility_default
void
Java_org_xcsoar_NativeView_onRotationSuggestion([[maybe_unused]] JNIEnv *env,
                                                [[maybe_unused]] jclass cls)
{
  const std::scoped_lock shutdown_lock{shutdown_mutex};

  if (CommonInterface::main_window != nullptr)
    CommonInterface::main_window->SendRotationSuggestion();
}

gcc_visibility_default
JNIEXPORT jstring JNICALL
Java_org_xcsoar_NativeView_onReceiveXCTrackTask(JNIEnv *env,
                                                [[maybe_unused]] jclass cls,
                                                jstring data)
try {
  ReceiveXCTrackTask(Java::String::GetUTFChars(env, data).c_str());
  return nullptr;
} catch (...) {
  return env->NewStringUTF(GetFullMessage(std::current_exception()).c_str());
}

gcc_visibility_default
JNIEXPORT jstring JNICALL
Java_org_xcsoar_NativeView_onReceiveTaskQRCode(JNIEnv *env,
                                               [[maybe_unused]] jclass cls,
                                               jstring text)
try {
  ReceiveTaskQRCode(Java::String::GetUTFChars(env, text).c_str());
  return nullptr;
} catch (...) {
  return env->NewStringUTF(GetFullMessage(std::current_exception()).c_str());
}

gcc_visibility_default
void
Java_org_xcsoar_NativeView_setStartupMode(JNIEnv *env,
                                          [[maybe_unused]] jclass cls,
                                          jstring mode)
{
#ifdef SIMULATOR_AVAILABLE
  if (mode == nullptr)
    return;

  const char *value = env->GetStringUTFChars(mode, nullptr);
  if (value == nullptr)
    return;

  /* Do not log here.  LogFile opens the data directory, and this
     runs before InitialiseDataPath(). */
  if (StringIsEqual(value, "simulator")) {
    global_simulator_flag = true;
    sim_set_in_cmd_line_flag = true;
  } else if (StringIsEqual(value, "fly")) {
    global_simulator_flag = false;
    sim_set_in_cmd_line_flag = true;
  }

  env->ReleaseStringUTFChars(mode, value);
#else
  (void)env;
  (void)mode;
#endif
}

static char android_replay_path[512];

/* CommandLine.cpp is not linked on Android. The opened IGC uses the
   same slot as desktop -replay. */
namespace CommandLine {
const char *replay_path;
double replay_time_scale = 6;
}

static UI::Notify replay_notify{[](){ CommandLine::StartReplay(); }};

gcc_visibility_default
void
Java_org_xcsoar_NativeView_setReplayFile(JNIEnv *env,
                                         [[maybe_unused]] jclass cls,
                                         jstring path)
{
  CommandLine::replay_path = nullptr;

  if (path == nullptr)
    return;

  const char *value = env->GetStringUTFChars(path, nullptr);
  if (value == nullptr)
    return;

  /* Do not log here.  This can run before InitialiseDataPath(). */
  const std::size_t length = StringLength(value);
  if (length > 0 && length < sizeof(android_replay_path)) {
    CopyString(android_replay_path, sizeof(android_replay_path), value);
    CommandLine::replay_path = android_replay_path;
    /* Cold start has no event queue yet.  Startup calls StartReplay().
       Sending now would leave the notify pending forever. */
    if (UI::event_queue != nullptr)
      replay_notify.SendNotification();
  }

  env->ReleaseStringUTFChars(path, value);
}

gcc_visibility_default
jboolean
Java_org_xcsoar_NativeView_isSimulatorNative([[maybe_unused]] JNIEnv *env,
                                             [[maybe_unused]] jclass cls)
{
#ifdef SIMULATOR_AVAILABLE
  return is_simulator() ? JNI_TRUE : JNI_FALSE;
#else
  return JNI_FALSE;
#endif
}

gcc_visibility_default
JNIEXPORT void JNICALL
Java_org_xcsoar_NativeView_runNative(JNIEnv *env, jobject obj,
                                     jobject _context,
                                     jobject _permission_manager,
                                     jint width, jint height,
                                     jint display_width, jint display_height,
                                     jint xdpi, jint ydpi, jint density_dpi,
                                     jstring product)
try {
  const std::scoped_lock shutdown_lock{shutdown_mutex};

  InitThreadDebug();

  const bool have_bluetooth = BluetoothHelper::Initialise(env);
  const bool have_usb_serial = UsbSerialHelper::Initialise(env);
  const bool have_ioio = IOIOHelper::Initialise(env);

  /* These class globals must be cleared before runNative can be
     entered again in the same process (e.g. surface recreate before
     System.exit).  Helper instances below are destroyed first because
     AtScopeExit runs in reverse registration order. */
  AtScopeExit(env) {
    IOIOHelper::Deinitialise(env);
    UsbSerialHelper::Deinitialise(env);
    BluetoothHelper::Deinitialise(env);
  };

  context = new Context(env, _context);
  AtScopeExit() {
    delete context;
    context = nullptr;
  };

  permission_manager = env->NewGlobalRef(_permission_manager);
  AtScopeExit(env) { env->DeleteGlobalRef(permission_manager); };

  const ScopeGlobalAsioThread global_asio_thread;
  const Net::ScopeInit net_init(asio_thread->GetEventLoop());

  InitialiseDataPath();
  AtScopeExit() { DeinitialiseDataPath(); };

  LogFormat("Starting %s", XCSoar_ProductToken);

  TextUtil::Initialise(env);
  AtScopeExit(env) { TextUtil::Deinitialise(env); };

  assert(native_view == nullptr);
  native_view = new NativeView(env, obj, width, height,
                               display_width, display_height,
                               xdpi, ydpi, density_dpi, product);
  AtScopeExit() {
    delete native_view;
    native_view = nullptr;
  };

  SoundUtil::Initialise(env);
  AtScopeExit(env) { SoundUtil::Deinitialise(env); };

  Vibrator::Initialise(env);
  vibrator = Vibrator::Create(env, *context);

  AtScopeExit() {
    delete vibrator;
    vibrator = nullptr;
  };

  if (have_bluetooth) {
    try {
      bluetooth_helper = new BluetoothHelper(env, *context,
                                             permission_manager);
    } catch (...) {
      LogError(std::current_exception(), "Failed to initialise Bluetooth");
    }
  }

  AtScopeExit() {
    delete bluetooth_helper;
    bluetooth_helper = nullptr;
  };

  if (have_usb_serial) {
    try {
      usb_serial_helper = new UsbSerialHelper(env, *context);
    } catch (...) {
      LogError(std::current_exception(), "Failed to initialise USB serial support");
    }
  }

  AtScopeExit() {
    delete usb_serial_helper;
    usb_serial_helper = nullptr;
  };

  if (have_ioio) {
    try {
      ioio_helper = new IOIOHelper(env);
    } catch (...) {
      LogError(std::current_exception(), "Failed to initialise IOIO");
    }
  }

  AtScopeExit() {
    delete ioio_helper;
    ioio_helper = nullptr;
  };

  try {
    saf_helper = new SAFHelper(env, *context);
  } catch (...) {
    LogError(std::current_exception(), "Failed to initialise SAF helper");
  }

  AtScopeExit() {
    delete saf_helper;
    saf_helper = nullptr;
  };

  ScreenGlobalInit screen_init;
  AtScopeExit() { Fonts::Deinitialize(); };

  AllowLanguage();
  AtScopeExit() { DisallowLanguage(); };

  InitLanguage();

  AtScopeExit() {
    if (CommonInterface::main_window != nullptr) {
      CommonInterface::main_window->Destroy();
      delete CommonInterface::main_window;
      CommonInterface::main_window = nullptr;
    }
  };

  {
    const ScopeUnlock shutdown_unlock{shutdown_mutex};

    if (Startup(screen_init.GetDisplay()))
      CommonInterface::main_window->RunEventLoop();
  }

  Shutdown();
} catch (...) {
  /* if an error occurs, rethrow the C++ exception as Java exception,
     to be displayed by the Java glue code */
  const auto msg = GetFullMessage(std::current_exception());
  jclass Exception = env->FindClass("java/lang/Exception");
  env->ThrowNew(Exception, msg.c_str());
}

gcc_visibility_default
JNIEXPORT void JNICALL
Java_org_xcsoar_NativeView_resizedNative(JNIEnv *env, jobject obj,
                                         jint width, jint height,
                                         jint inset_left, jint inset_top,
                                         jint inset_right, jint inset_bottom,
                                         jint shape_left, jint shape_top,
                                         jint shape_right, jint shape_bottom)
{
  const std::scoped_lock shutdown_lock{shutdown_mutex};

  if (auto *main_window = NativeView::GetPointer(env, obj)) {
    main_window->AnnounceSafeAreaInsets(std::max(inset_left, 0),
                                        std::max(inset_top, 0),
                                        std::max(inset_right, 0),
                                        std::max(inset_bottom, 0),
                                        std::max(shape_left, 0),
                                        std::max(shape_top, 0),
                                        std::max(shape_right, 0),
                                        std::max(shape_bottom, 0));
    main_window->AnnounceResize({width, height});
  }

  if (event_queue == nullptr)
    return;

  event_queue->Purge(UI::Event::RESIZE);

  UI::Event event(UI::Event::RESIZE, PixelPoint(width, height));
  event_queue->Inject(event);
}

gcc_visibility_default
JNIEXPORT void JNICALL
Java_org_xcsoar_NativeView_surfaceDestroyedNative(JNIEnv *env, jobject obj)
{
  const std::scoped_lock shutdown_lock{shutdown_mutex};

  if (auto *main_window = NativeView::GetPointer(env, obj))
    main_window->InvokeSurfaceDestroyed();
}

gcc_visibility_default
JNIEXPORT void JNICALL
Java_org_xcsoar_NativeView_pauseNative(JNIEnv *env, jobject obj)
{
  const std::scoped_lock shutdown_lock{shutdown_mutex};

  if (event_queue == nullptr)
    /* event subsystem is not initialized, there is nothing to pause */
    return;

  auto *main_window = NativeView::GetPointer(env, obj);
  if (main_window == nullptr)
    return;

  main_window->Pause();
}

gcc_visibility_default
JNIEXPORT void JNICALL
Java_org_xcsoar_NativeView_resumeNative(JNIEnv *env, jobject obj)
{
  const std::scoped_lock shutdown_lock{shutdown_mutex};

  if (event_queue == nullptr)
    /* event subsystem is not initialized, there is nothing to pause */
    return;

  auto *main_window = NativeView::GetPointer(env, obj);
  if (main_window == nullptr)
    return;

  main_window->Resume();
}

gcc_visibility_default
JNIEXPORT void JNICALL
Java_org_xcsoar_NativeView_setHapticFeedback([[maybe_unused]] JNIEnv *env, [[maybe_unused]] jobject obj,
                                             jboolean on)
{
  GlobalSettings::haptic_feedback = on;
}
