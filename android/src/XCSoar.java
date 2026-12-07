// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

package org.xcsoar;

import java.util.Map;
import java.util.TreeMap;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.app.PendingIntent;
import android.content.DialogInterface;
import android.os.Bundle;
import android.text.Html;
import android.text.method.LinkMovementMethod;
import android.view.MotionEvent;
import android.view.KeyEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.WindowMetrics;
import android.graphics.Insets;
import android.graphics.Rect;
import android.widget.TextView;
import android.widget.Toast;
import android.os.Build;
import android.os.Environment;
import android.os.PowerManager;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.os.IBinder;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.BroadcastReceiver;
import android.content.ServiceConnection;
import android.content.ComponentName;
import android.content.pm.PackageManager;
import android.hardware.usb.UsbManager;
import android.content.res.Configuration;
import android.util.Log;
import android.provider.Settings;

public class XCSoar extends Activity implements PermissionManager {
  private static final String TAG = "XCSoar";

  private static NativeView nativeView;

  /**
   * Predictive-back registration used on Android 16+, where
   * {@link KeyEvent#KEYCODE_BACK} is no longer dispatched.
   * Registered after {@link #initNative()} creates native input.
   * Typed as Object so older Android never loads
   * {@code OnBackInvokedCallback}.
   */
  private Object predictiveBack;

  /**
   * The activity that currently owns the process.  A quick relaunch
   * can construct a new instance before the exiting one is destroyed;
   * onDestroy() must not System.exit() in that case.
   */
  private static XCSoar currentActivity;

  private Handler mainHandler;
  private PermissionHelper permissionHelper;

  PowerManager.WakeLock wakeLock;

  BatteryReceiver batteryReceiver;

  /**
   * These are the flags initially set on our #Window.  Those flag
   * will be preserved by WindowUtil.leaveFullScreenMode().
   */
  int initialWindowFlags;

  boolean fullScreen = false;


  @Override protected void onCreate(Bundle savedInstanceState) {
    super.onCreate(savedInstanceState);

    Log.d(TAG, "ABI=" + Build.CPU_ABI);
    Log.d(TAG, "PRODUCT=" + Build.PRODUCT);
    Log.d(TAG, "MANUFACTURER=" + Build.MANUFACTURER);
    Log.d(TAG, "MODEL=" + Build.MODEL);
    Log.d(TAG, "DEVICE=" + Build.DEVICE);
    Log.d(TAG, "BOARD=" + Build.BOARD);
    Log.d(TAG, "FINGERPRINT=" + Build.FINGERPRINT);

    currentActivity = this;

    if (!Loader.loaded) {
      TextView tv = new TextView(this);
      tv.setText("Failed to load the native XCSoar libary.\n" +
                 "Report this problem to us, and include the following information:\n" +
                 "ABI=" + Build.CPU_ABI + "\n" +
                 "PRODUCT=" + Build.PRODUCT + "\n" +
                 "FINGERPRINT=" + Build.FINGERPRINT + "\n" +
                 "error=" + Loader.error);
      setContentView(tv);
      return;
    }

    mainHandler = new Handler(Looper.getMainLooper());

    /* Retry starting the foreground service when location or
       notification permissions are granted.  The initial
       startMyService() call in Startup.cpp may fail on Android 14+
       because ACCESS_FINE_LOCATION is not yet granted when
       startForeground() is called.  Re-calling startService() after
       notification permission is granted refreshes the notification
       so it becomes visible to the user. */
    final Runnable retryStartService = () -> {
      if (nativeView != null)
        nativeView.startMyService();
    };

    permissionHelper = new PermissionHelper(this, mainHandler,
      retryStartService, retryStartService);

    NativeView.initNative();

    NetUtil.initialise(this);

    SoundUtil.preload(this);

    IOIOHelper.onCreateContext(this);

    final Window window = getWindow();
    window.requestFeature(Window.FEATURE_NO_TITLE);

    /* Enable edge-to-edge display for SDK 30+. This is what EdgeToEdge.enable()
       does under the hood and is required for proper edge-to-edge support on
       Android 15+. The existing inset handling in applyFullScreen() handles
       the layout margins correctly. */
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
      window.setDecorFitsSystemWindows(false);
    }

    TextView tv = new TextView(this);
    tv.setText("Loading XCSoar...");
    setContentView(tv);

    /* after setContentView(), Android has initialised a few default
       window flags, which we now remember for
       WindowUtil.leaveFullScreenMode() to avoid clearing those */
    initialWindowFlags = window.getAttributes().flags;

    /* Apply fullscreen mode early (with default value = true) to avoid
       visible layout changes when the native code loads the profile.
       The default fullscreen setting is true (DisplaySettings::SetDefaults()).
       If the user has disabled fullscreen in their profile, it will be
       updated later by native code via setFullScreen(). */
    fullScreen = true;
    applyFullScreen();

    submitConfiguration(getResources().getConfiguration());

    batteryReceiver = new BatteryReceiver();
    BroadcastUtil.registerReceiver(this, batteryReceiver,
                                   new IntentFilter(Intent.ACTION_BATTERY_CHANGED));

    /* POST_NOTIFICATIONS permission will be requested through the consent dialog
       flow when needed (e.g., when the foreground service needs to start).
       This ensures the consent rationale is always shown before requesting permission. */
  }

  private void registerPredictiveBack() {
    if (Build.VERSION.SDK_INT < 36 || predictiveBack != null)
      return;

    predictiveBack = PredictiveBack.register(this);
  }

  /**
   * Drop the consuming callback so the activity can handle Back
   * (finish / system navigation) when native input is gone.
   */
  private void unregisterPredictiveBack() {
    if (predictiveBack == null)
      return;

    PredictiveBack.unregister(this, predictiveBack);
    predictiveBack = null;
  }

  private void quit() {
    nativeView = null;
    unregisterPredictiveBack();

    TextView tv = new TextView(XCSoar.this);
    tv.setText("Shutting down XCSoar...");
    setContentView(tv);

    finish();
  }

  final Handler quitHandler = new Handler() {
    public void handleMessage(Message msg) {
      quit();
    }
  };

  final Handler errorHandler = new Handler() {
    public void handleMessage(Message msg) {
      nativeView = null;
      unregisterPredictiveBack();
      TextView tv = new TextView(XCSoar.this);
      tv.setText(msg.obj.toString());
      setContentView(tv);
    }
  };

  private void acquireWakeLock() {
    final Window window = getWindow();
    window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

    if (wakeLock != null)
      return;

    // Obtain an instance of the Android PowerManager class
    PowerManager pm = (PowerManager)getSystemService(Context.POWER_SERVICE);

    // Create a WakeLock instance to keep the screen from timing out
    // Note: FULL_WAKE_LOCK is deprecated in favor of FLAG_KEEP_SCREEN_ON
    wakeLock = pm.newWakeLock(PowerManager.FULL_WAKE_LOCK|
                              PowerManager.ACQUIRE_CAUSES_WAKEUP, TAG);

    // Activate the WakeLock
    wakeLock.acquire();
  }

  final Handler wakeLockHandler = new Handler() {
      public void handleMessage(Message msg) {
        acquireWakeLock();
      }
    };

  final Handler fullScreenHandler = new Handler() {
      public void handleMessage(Message msg) {
        /* Called by native code when the fullscreen setting is loaded from
           the profile. This may override the initial default value that was
           applied in onCreate(). */
        fullScreen = msg.what != 0;
        applyFullScreen();
      }
    };

  private boolean isInMultiWindowModeCompat() {
    /* isInMultiWindowMode() was added in API 24 (Android 7.0) */
    return Build.VERSION.SDK_INT >= 24
      ? isInMultiWindowMode()
      : false;
  }

  boolean wantFullScreen() {
    return Loader.loaded && fullScreen && !isInMultiWindowModeCompat();
  }

  void applyFullScreen() {
    final Window window = getWindow();
    if (wantFullScreen())
      WindowUtil.enterFullScreenMode(window);
    else
      WindowUtil.leaveFullScreenMode(window, initialWindowFlags);
    
    if (nativeView != null && Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
      final View decorView = window.getDecorView();
      decorView.post(new Runnable() {
        @Override
        public void run() {
          if (nativeView == null)
            return;

          boolean is_fullscreen = wantFullScreen();
          android.view.ViewGroup.LayoutParams layoutParams = nativeView.getLayoutParams();
          
          if (layoutParams instanceof android.view.ViewGroup.MarginLayoutParams) {
            android.view.ViewGroup.MarginLayoutParams marginParams =
              (android.view.ViewGroup.MarginLayoutParams) layoutParams;
            
            if (is_fullscreen) {
              marginParams.setMargins(0, 0, 0, 0);
            } else {
              WindowMetrics windowMetrics = getWindowManager().getCurrentWindowMetrics();
              final WindowInsets windowInsets = windowMetrics.getWindowInsets();
              Insets insets = windowInsets.getInsets(
                WindowInsets.Type.statusBars() |
                WindowInsets.Type.navigationBars() |
                WindowInsets.Type.displayCutout());
              marginParams.setMargins(insets.left, insets.top, insets.right, insets.bottom);
            }
            nativeView.setLayoutParams(marginParams);
          }
        }
      });
    }
    
    if (nativeView != null && Loader.loaded) {
      final View decorView = window.getDecorView();
      decorView.post(new Runnable() {
        @Override
        public void run() {
          decorView.post(new Runnable() {
            @Override
            public void run() {
              if (nativeView == null)
                return;

              /* let NativeView determine the insets; hard-coding
                 zeroes here would drop the safe area whenever the
                 user toggles full screen mode */
              nativeView.reportSize();
            }
          });
        }
      });
    }
  }

  public void initNative() {
    if (!Loader.loaded)
      return;

    /* check if external storage is available; XCSoar doesn't work as
       long as external storage is being forwarded to a PC */
    String state = Environment.getExternalStorageState();
    if (!Environment.MEDIA_MOUNTED.equals(state)) {
      unregisterPredictiveBack();
      TextView tv = new TextView(this);
      tv.setText("External storage is not available (state='" + state
                 + "').  Please turn off USB storage.");
      setContentView(tv);
      return;
    }

    nativeView = new NativeView(this, quitHandler,
                                wakeLockHandler, fullScreenHandler,
                                errorHandler,
                                this);
    setContentView(nativeView);
    // Receive keyboard events
    nativeView.setFocusableInTouchMode(true);
    nativeView.setFocusable(true);
    nativeView.requestFocus();
    registerPredictiveBack();
  }

  @Override protected void onPause() {
    if (nativeView != null)
      nativeView.onPause();
    super.onPause();
  }

  private void getHapticFeedbackSettings() {
    boolean hapticFeedbackEnabled;
    try {
      hapticFeedbackEnabled =
        (Settings.System.getInt(getContentResolver(),
                                Settings.System.HAPTIC_FEEDBACK_ENABLED)) != 0;
    } catch (Settings.SettingNotFoundException e) {
      hapticFeedbackEnabled = false;
    }

    if (nativeView != null)
      nativeView.setHapticFeedback(hapticFeedbackEnabled);
  }

  @Override protected void onNewIntent(Intent intent) {
    super.onNewIntent(intent);
    setIntent(intent);

    /* an IOIO plugged in while XCSoar runs (launchMode singleInstance
       delivers USB_*_ATTACHED here); wake the connect attempt that is
       waiting for it */
    final String action = intent.getAction();
    if (UsbManager.ACTION_USB_ACCESSORY_ATTACHED.equals(action) ||
        UsbManager.ACTION_USB_DEVICE_ATTACHED.equals(action))
      IOIOHelper.onUsbAttached();

    NativeView.applyLaunchIntent(this, false);
  }

  @Override protected void onResume() {
    super.onResume();

    if (!Loader.loaded)
      return;

    if (nativeView != null)
      nativeView.onResume();
    else
      initNative();
    getHapticFeedbackSettings();

    /* Resume processing permission queue if there are pending requests */
    if (permissionHelper != null)
      permissionHelper.resumePermissionProcessing();
  }

  @Override protected void onDestroy()
  {
    unregisterPredictiveBack();

    if (!Loader.loaded) {
      super.onDestroy();
      return;
    }

    /* A newer activity is already running in this process (quick
       relaunch).  Leave JNI and the VM alone. */
    if (currentActivity != this) {
      super.onDestroy();
      return;
    }

    currentActivity = null;

    /* Mark the app as shutting down so that MyService will not restart
       itself after System.exit() kills the process.  The flag must be
       written synchronously (commit(), not apply()) because
       System.exit() follows shortly. */
    getApplicationContext()
      .getSharedPreferences("xcsoar_service", Context.MODE_PRIVATE)
      .edit()
      .putBoolean("app_shutdown", true)
      .commit();

    try {
      stopService(new Intent(this, org.xcsoar.MyService.class));
    } catch (Exception e) {
      /* Ignore exceptions when stopping service during app shutdown.
         The service will be cleaned up by the system if needed. */
    }

    if (batteryReceiver != null) {
      unregisterReceiver(batteryReceiver);
      batteryReceiver = null;
    }

    nativeView = null;

    // Release the WakeLock instance to re-enable screen timeouts
    if (wakeLock != null) {
      wakeLock.release();
      wakeLock = null;
    }

    IOIOHelper.onDestroyContext();

    NativeView.deinitNative();

    super.onDestroy();
    System.exit(0);
  }

  @Override public boolean onKeyDown(int keyCode, final KeyEvent event) {
    if (nativeView != null && nativeView.onKeyDown(keyCode, event))
      return true;

    return super.onKeyDown(keyCode, event);
  }

  @Override public boolean onKeyUp(int keyCode, final KeyEvent event) {
    if (nativeView != null && nativeView.onKeyUp(keyCode, event))
      return true;

    return super.onKeyUp(keyCode, event);
  }

  @Override public void onWindowFocusChanged(boolean hasFocus) {
    if (hasFocus && wantFullScreen()) {
      /* some Android don't restore fullscreen settings after returning to
         this app or after orientation changes, so we need to reapply all
         fullscreen settings (immersive mode + display cutout mode) manually */
      WindowUtil.enterFullScreenMode(getWindow());
    }

    super.onWindowFocusChanged(hasFocus);
  }

  @Override
  public void onMultiWindowModeChanged(boolean isInMultiWindowMode) {
    applyFullScreen();
  }

  @Override public boolean dispatchTouchEvent(final MotionEvent ev) {
    if (nativeView != null) {
      nativeView.onTouchEvent(ev);
      return true;
    } else
      return super.dispatchTouchEvent(ev);
  }

  private void submitConfiguration(Configuration config) {
    final boolean nightMode = (config.uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
    NativeView.onConfigurationChangedNative(nightMode);
  }

  @Override public void onConfigurationChanged(Configuration newConfig) {
    super.onConfigurationChanged(newConfig);
    submitConfiguration(newConfig);

    /* Reapply fullscreen settings after orientation change.
       The display cutout mode and window layout parameters can be reset
       during orientation changes, so we need to reapply them. */
    applyFullScreen();
    
    /* applyFullScreen() will handle updating the native view with the correct size.
       No need to duplicate the logic here - applyFullScreen() already posts to decorView
       to ensure layout is complete before getting the SurfaceView size. */
  }

  @Override
  public synchronized void onRequestPermissionsResult(int requestCode, String[] permissions,
                                                      int[] grantResults) {
    if (requestCode == REQUEST_CODE_CAMERA) {
      if (grantResults.length > 0 &&
          grantResults[0] == PackageManager.PERMISSION_GRANTED)
        startQRScanner();
      else
        /* say so rather than returning to the map with no explanation
           for why nothing happened */
        Toast.makeText(this, "No camera permission",
                       Toast.LENGTH_LONG).show();
      return;
    }

    if (permissionHelper != null) {
      permissionHelper.onRequestPermissionsResult(requestCode, permissions, grantResults);
    }
  }

  /* virtual methods from PermissionManager */

  @Override
  public boolean requestPermission(String permission, PermissionHandler handler) {
    if (permissionHelper != null)
      return permissionHelper.requestPermission(permission, handler);
    return false;
  }

  @Override
  public synchronized void cancelRequestPermission(PermissionHandler handler) {
    if (permissionHelper != null)
      permissionHelper.cancelRequestPermission(handler);
  }

  @Override
  public boolean areLocationPermissionsGranted() {
    if (permissionHelper != null)
      return permissionHelper.areLocationPermissionsGranted();
    return false;
  }

  @Override
  public boolean isNotificationPermissionGranted() {
    if (permissionHelper != null)
      return permissionHelper.isNotificationPermissionGranted();
    return true;
  }

  @Override
  public void requestAllLocationPermissionsDirect() {
    if (permissionHelper != null)
      permissionHelper.requestAllLocationPermissionsDirect();
  }

  @Override
  public void requestNotificationPermissionDirect() {
    if (permissionHelper != null)
      permissionHelper.requestNotificationPermissionDirect();
  }

  @Override
  public void suppressPermissionDialogs() {
    if (permissionHelper != null)
      permissionHelper.suppressPermissionDialogs();
  }

  @Override
  public void onDisclosureResult(boolean accepted) {
    if (permissionHelper != null)
      permissionHelper.onDisclosureResult(accepted);
  }

  // ---- SAF (Storage Access Framework) support ----

  private SAFHelper safHelper;

  /**
   * Called from native code to launch the system document-tree picker
   * for a given volume UUID.
   *
   * This method is intentionally non-blocking. If called from the UI
   * thread, it launches directly; otherwise it posts to the UI thread.
   */
  public void launchSAFTreePicker(String volumeUuid) {
    final Runnable launch = () -> {
      try {
        if (safHelper == null)
          safHelper = new SAFHelper(this);

        Intent intent = safHelper.buildOpenTreeIntent(volumeUuid);
        startActivityForResult(intent, SAFHelper.REQUEST_CODE_OPEN_TREE);
      } catch (Exception e) {
        Log.e(TAG, "Failed to launch SAF tree picker", e);
      }
    };

    if (android.os.Looper.myLooper() == android.os.Looper.getMainLooper()) {
      launch.run();
    } else {
      runOnUiThread(launch);
    }
  }

  /**
   * Called from native code to let the pilot choose the folder XCSoar
   * installs updates from, on any volume.  XCSoar asks only for read
   * access; see SAFHelper.persistUpdateTree().
   */
  public void launchSAFUpdatePicker() {
    runOnUiThread(() -> {
      try {
        if (safHelper == null)
          safHelper = new SAFHelper(this);

        Intent intent = safHelper.buildOpenTreeIntent(null);
        /* Intent.removeFlags() needs API 26 */
        intent.setFlags(intent.getFlags() &
                        ~Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        startActivityForResult(intent, SAFHelper.REQUEST_CODE_UPDATE_TREE);
      } catch (Exception e) {
        Log.e(TAG, "Failed to launch SAF update folder picker", e);
        onSoftwarePickerFailed(e.toString());
      }
    });
  }

  private static final int REQUEST_CODE_PICK_PACKAGE = 0x5AF2;

  /**
   * Called from native code to let the pilot pick an APK to install,
   * anywhere Android's file picker reaches (also the downloads, which
   * the folder picker refuses since Android 11).
   */
  public void launchSoftwareFilePicker() {
    runOnUiThread(() -> {
      try {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        /* some providers, e.g. of USB sticks, do not know the APK
           type */
        intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[]{
            "application/vnd.android.package-archive",
            "application/octet-stream",
          });
        startActivityForResult(intent, REQUEST_CODE_PICK_PACKAGE);
      } catch (Exception e) {
        Log.e(TAG, "Failed to launch the file picker", e);
        onSoftwarePickerFailed(e.toString());
      }
    });
  }

  // ---- Task QR code scanner ----

  /**
   * Called from native code to open the camera and scan a task QR
   * code.  Acquires the camera permission first if necessary.
   *
   * Like launchSAFTreePicker(), this never blocks: the scanner
   * Activity delivers the decoded task to native code itself.
   */
  private static final int REQUEST_CODE_CAMERA = 0x7101;

  public void scanQRCode() {
    runOnUiThread(() -> {
      /* request the camera directly instead of going through
         PermissionHelper: that shortcuts every request to "granted"
         in simulator mode without actually asking, which would leave
         the scanner staring at a camera it may not open */
      if (Build.VERSION.SDK_INT >= 23 &&
          checkSelfPermission(Manifest.permission.CAMERA)
          != PackageManager.PERMISSION_GRANTED) {
        requestPermissions(new String[]{Manifest.permission.CAMERA},
                           REQUEST_CODE_CAMERA);
        return;
      }

      startQRScanner();
    });
  }

  private void startQRScanner() {
    try {
      startActivity(new Intent(this, QRScannerActivity.class));
    } catch (Exception e) {
      Log.e(TAG, "Failed to start QR scanner", e);
    }
  }

  @Override
  protected void onActivityResult(int requestCode, int resultCode,
                                   Intent data) {
    super.onActivityResult(requestCode, resultCode, data);

    if (requestCode == SAFHelper.REQUEST_CODE_OPEN_TREE) {
      if (resultCode == RESULT_OK && data != null) {
        android.net.Uri treeUri = data.getData();
        if (treeUri != null) {
          if (safHelper == null)
            safHelper = new SAFHelper(this);
          if (safHelper.persistTreePermission(treeUri)) {
            // Notify native code so it can re-enumerate volumes.
            onSAFPermissionGranted(treeUri.toString());
          }
        }
      }

    } else if (requestCode == SAFHelper.REQUEST_CODE_UPDATE_TREE) {
      if (resultCode == RESULT_OK && data != null &&
          data.getData() != null) {
        if (safHelper == null)
          safHelper = new SAFHelper(this);
        /* null: Android refused the grant */
        onSoftwareFolderChosen(safHelper.persistUpdateTree(data.getData())
                               ? data.getData().toString()
                               : null);
      }
    } else if (requestCode == REQUEST_CODE_PICK_PACKAGE) {
      if (resultCode == RESULT_OK && data != null &&
          data.getData() != null)
        onSoftwareFileChosen(data.getData().toString());
    }
  }

  /**
   * JNI callback: install the APK the pilot has just picked.
   */
  private static native void onSoftwareFileChosen(String uri);

  /**
   * JNI callback: list the update folder the pilot has just chosen,
   * or report that Android refused it (null).
   */
  private static native void onSoftwareFolderChosen(String treeUri);

  /**
   * JNI callback: the folder or file picker of the software update
   * did not open, e.g. because no app provides it.
   */
  private static native void onSoftwarePickerFailed(String message);

  /**
   * JNI callback: notify native StorageManager that a new SAF
   * tree permission was granted.
   */
  private static native void onSAFPermissionGranted(String treeUri);
}
