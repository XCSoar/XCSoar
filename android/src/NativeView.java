// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

package org.xcsoar;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;
import android.util.Log;
import android.util.DisplayMetrics;
import android.app.Activity;
import android.view.MotionEvent;
import android.view.KeyEvent;
import android.view.Surface;
import android.view.SurfaceView;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.ViewParent;
import android.view.RoundedCorner;
import android.view.Window;
import android.view.WindowInsets;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.widget.Toast;
import android.net.Uri;
import android.database.Cursor;
import android.provider.OpenableColumns;
import android.content.Intent;
import android.content.ClipData;
import android.content.Context;
import android.content.res.Resources;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.provider.Settings;
import android.webkit.MimeTypeMap;

import java.util.ArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

class EGLException extends Exception {
  private static final long serialVersionUID = 5928634879321047581L;

  public EGLException(String _msg) {
    super(_msg);
  }
};

/**
 * A #View which calls the native part of XCSoar.
 */
class NativeView extends SurfaceView
  implements SurfaceHolder.Callback, Runnable {
  private static final String TAG = "XCSoar";

  /**
   * Filters touch events to reject system edge gestures.
   */
  private final EdgeTouchFilter edgeTouchFilter = new EdgeTouchFilter();

  /**
   * A native pointer to a C++ #TopWindow instance.
   */
  private long ptr;

  final PermissionManager permissionManager;

  final Handler quitHandler, wakelockhandler, fullScreenHandler, errorHandler;

  Resources resources;

  final boolean hasKeyboard;

  /**
   * Is the extension ARB_texture_non_power_of_two present?  If yes,
   * then textures can have any size, not just power of two.
   */
  static boolean textureNonPowerOfTwo;

  Thread thread;

  /**
   * Listens for physical device orientation changes to offer a
   * rotation suggestion button (like Android's Rotate Suggestions).
   */
  private RotationListener rotationListener;

  /*
   * Check if running in simulator mode (user chose "simulator" on startup)
   */
  private static native boolean isSimulatorNative();

  public static boolean isSimulator() {
    try {
      return isSimulatorNative();
    } catch (UnsatisfiedLinkError e) {
      return false;
    }
  }

  /**
   * Launch the SAF document-tree picker for a given volume UUID.
   * Called from native code when the user selects a volume that
   * does not yet have a persisted SAF tree permission.
   */
  void launchSAFTreePicker(String volumeUuid) {
    final Context ctx = getContext();
    if (ctx instanceof XCSoar) {
      ((XCSoar) ctx).launchSAFTreePicker(volumeUuid);
    }
  }

  /**
   * Let the pilot choose the folder XCSoar installs updates from.
   */
  void launchSAFUpdatePicker() {
    final Context ctx = getContext();
    if (ctx instanceof XCSoar) {
      ((XCSoar) ctx).launchSAFUpdatePicker();
    }
  }

  /**
   * Let the pilot pick an APK to install.
   */
  void launchSoftwareFilePicker() {
    final Context ctx = getContext();
    if (ctx instanceof XCSoar) {
      ((XCSoar) ctx).launchSoftwareFilePicker();
    }
  }

  /**
   * Start the foreground service.  Called from native code after the
   * user chooses Fly mode (not called in Simulator mode because
   * IGC logging and safety warnings are not needed in simulation).
   */
  void startMyService() {
    final Context context = getContext();

    try {
      if (Build.VERSION.SDK_INT >= 34) {
        final String fgsPermission = "android.permission.FOREGROUND_SERVICE_LOCATION";
        if (context.checkSelfPermission(fgsPermission) ==
            android.content.pm.PackageManager.PERMISSION_GRANTED) {
          context.startService(new Intent(context, MyService.class));
        } else {
          permissionManager.requestPermission(fgsPermission, null);
          try {
            context.startService(new Intent(context, MyService.class));
          } catch (SecurityException e) {
            /* Expected on Android 14+ without permission */
          }
        }
      } else {
        context.startService(new Intent(context, MyService.class));
      }
    } catch (IllegalStateException e) {
      /* Android may not allow starting a service in this state */
    } catch (SecurityException e) {
      /* Expected on Android 14+ without FOREGROUND_SERVICE_LOCATION */
    }
  }

  public NativeView(Activity context, Handler _quitHandler,
                    Handler _wakeLockHandler,
                    Handler _fullScreenHandler,
                    Handler _errorHandler,
                    PermissionManager permissionManager) {
    super(context);

    quitHandler = _quitHandler;
    wakelockhandler = _wakeLockHandler;
    fullScreenHandler = _fullScreenHandler;
    errorHandler = _errorHandler;
    this.permissionManager = permissionManager;

    resources = context.getResources();

    hasKeyboard = resources.getConfiguration().keyboard !=
      Configuration.KEYBOARD_NOKEYS;

    SurfaceHolder holder = getHolder();
    holder.addCallback(this);
    holder.setType(SurfaceHolder.SURFACE_TYPE_GPU);

    /* the insets can change without a surface change, e.g. when the
       user switches to gesture navigation or rotates the device; keep
       the native safe area up to date */
    setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
      @Override
      public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
        WindowInsets result = edgeTouchFilter.onApplyWindowInsets(v, insets);
        reportSize();
        return result;
      }
    });
    requestApplyInsets(); // trigger initial inset calculation

    rotationListener = new RotationListener(context);
  }

  private void start() {
    thread = new Thread(this, "NativeMain");
    thread.start();
  }

  /**
   * Called from TopCanvas::AcquireSurface() (native code).
   */
  private Surface getSurface() {
    return getHolder().getSurface();
  }

  /**
   * Called from native code.
   */
  void acquireWakeLock() {
    wakelockhandler.sendEmptyMessage(0);
  }

  /**
   * Called from native code.
   */
  void setFullScreen(boolean fullScreen) {
    fullScreenHandler.sendEmptyMessage(fullScreen ? 1 : 0);
  }

  /**
   * Check if the system auto-rotate setting is enabled.
   * Called from native code.
   */
  private boolean isAutoRotateEnabled() {
    try {
      return android.provider.Settings.System.getInt(
        getContext().getContentResolver(),
        android.provider.Settings.System.ACCELEROMETER_ROTATION) == 1;
    } catch (Exception e) {
      return false;
    }
  }

  private boolean setRequestedOrientation(int requestedOrientation) {
    try {
      ((Activity)getContext()).setRequestedOrientation(requestedOrientation);
      return true;
    } catch (Exception e) {
      /* even though undocumented, there are reports of
         setRequestedOrientation() throwing IllegalStateException */
      Log.e(TAG, "setRequestedOrientation error", e);
      return false;
    }
  }

  @Override public void surfaceCreated(SurfaceHolder holder) {
    if (rotationListener != null && rotationListener.canDetectOrientation())
      rotationListener.enable();
  }

  @Override public void surfaceChanged(SurfaceHolder holder, int format,
                                       int width, int height) {
    if (thread == null || !thread.isAlive())
      start();

    Context context = getContext();
    if (context instanceof Activity) {
      Activity activity = (Activity)context;
      Window window = activity.getWindow();

      if (isFullScreen())
        WindowUtil.enterFullScreenMode(window);
      else
        WindowUtil.leaveFullScreenMode(window, 0);
    }

    reportSize(width, height);
  }

  /**
   * Is the surface currently laid out edge to edge, i.e. does it
   * extend into the areas covered by the system bars and the display
   * cutout?
   */
  private boolean isFullScreen() {
    Context context = getContext();
    if (!(context instanceof Activity))
      return false;

    Activity activity = (Activity)context;
    if (activity instanceof org.xcsoar.XCSoar)
      return ((org.xcsoar.XCSoar)activity).wantFullScreen();

    int systemUiVisibility = activity.getWindow().getDecorView()
      .getSystemUiVisibility();
    return (systemUiVisibility & View.SYSTEM_UI_FLAG_FULLSCREEN) != 0 ||
      (systemUiVisibility & View.SYSTEM_UI_FLAG_HIDE_NAVIGATION) != 0;
  }

  /**
   * Report the surface size and the area covered by system UI to the
   * native code.
   */
  void reportSize(int width, int height) {
    if (width <= 0 || height <= 0)
      return;

    /* Outside full screen mode the view is already laid out inside
       the system bars and the display cutout, so the whole surface
       is the safe area.  Only in full screen mode does the surface
       extend into those areas.  Rounded corners and waterfall
       edges are a property of the display: they still clip the
       surface once it is edge-to-edge. */
    int[] overlay = new int[]{0, 0, 0, 0};
    int[] shape = new int[]{0, 0, 0, 0};
    if (isFullScreen()) {
      overlay = getOverlayInsets();
      shape = getShapeInsets();
    }

    resizedNative(width, height,
                  overlay[0], overlay[1], overlay[2], overlay[3],
                  shape[0], shape[1], shape[2], shape[3]);
  }

  /**
   * Report the current surface size, e.g. after the insets have
   * changed without a surface change.
   */
  void reportSize() {
    if (thread == null || !thread.isAlive())
      return;

    reportSize(getWidth(), getHeight());
  }

  /**
   * Area reserved for system UI (status bar, navigation bar, display
   * cutout), as {left, top, right, bottom}.  These edges can be
   * stretched into.  Rounded corners are not included.  The reserved
   * bar size is reported even while full screen hides the bars, so
   * unstretched InfoBoxes still sit above the home indicator.
   */
  private int[] getOverlayInsets() {
    int[] result = new int[]{0, 0, 0, 0};

    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M)
      return result;

    WindowInsets insets = getRootWindowInsets();
    if (insets == null)
      return result;

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
      /* systemBars() is 0 while the bars are hidden; ignoringVisibility
         keeps the reserved size so unstretched InfoBoxes stay clear */
      android.graphics.Insets bars =
        insets.getInsetsIgnoringVisibility(WindowInsets.Type.systemBars());
      android.graphics.Insets cutout =
        insets.getInsets(WindowInsets.Type.displayCutout());
      result[0] = Math.max(bars.left, cutout.left);
      result[1] = Math.max(bars.top, cutout.top);
      result[2] = Math.max(bars.right, cutout.right);
      result[3] = Math.max(bars.bottom, cutout.bottom);
      return result;
    }

    /* Android 10 and below: getSystemWindowInsets() is 0 in
       immersive mode; getStableInset*() is the reserved bar size */
    result[0] = Math.max(insets.getSystemWindowInsetLeft(),
                         insets.getStableInsetLeft());
    result[1] = Math.max(insets.getSystemWindowInsetTop(),
                         insets.getStableInsetTop());
    result[2] = Math.max(insets.getSystemWindowInsetRight(),
                         insets.getStableInsetRight());
    result[3] = Math.max(insets.getSystemWindowInsetBottom(),
                         insets.getStableInsetBottom());

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
      android.view.DisplayCutout cutout = insets.getDisplayCutout();
      if (cutout != null) {
        result[0] = Math.max(result[0], cutout.getSafeInsetLeft());
        result[1] = Math.max(result[1], cutout.getSafeInsetTop());
        result[2] = Math.max(result[2], cutout.getSafeInsetRight());
        result[3] = Math.max(result[3], cutout.getSafeInsetBottom());
      }
    }

    return result;
  }

  /**
   * Inset so the corner of an axis-aligned rectangle sits on a
   * quarter-circle of the given radius: R * (1 - 1/sqrt(2)).
   */
  private static int roundedCornerInset(int radius) {
    if (radius <= 0)
      return 0;
    return (int)Math.ceil(radius * (1.0 - 1.0 / Math.sqrt(2.0)));
  }

  private static void applyRoundedCorner(WindowInsets insets, int position,
                                         int[] result,
                                         boolean left, boolean top) {
    RoundedCorner corner = insets.getRoundedCorner(position);
    if (corner == null)
      return;

    final int inset = roundedCornerInset(corner.getRadius());
    if (inset <= 0)
      return;

    if (left)
      result[0] = Math.max(result[0], inset);
    else
      result[2] = Math.max(result[2], inset);
    if (top)
      result[1] = Math.max(result[1], inset);
    else
      result[3] = Math.max(result[3], inset);
  }

  /**
   * Physical display shape: waterfall edges and rounded corners.
   * Stretching into these only clips the pixels; they are never
   * optional.
   */
  private int[] getShapeInsets() {
    int[] result = new int[]{0, 0, 0, 0};

    WindowInsets insets = getRootWindowInsets();
    if (insets == null)
      return result;

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
      android.view.DisplayCutout cutout = insets.getDisplayCutout();
      if (cutout != null) {
        android.graphics.Insets w = cutout.getWaterfallInsets();
        result[0] = Math.max(result[0], w.left);
        result[1] = Math.max(result[1], w.top);
        result[2] = Math.max(result[2], w.right);
        result[3] = Math.max(result[3], w.bottom);
      }
    }

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      applyRoundedCorner(insets, RoundedCorner.POSITION_TOP_LEFT,
                         result, true, true);
      applyRoundedCorner(insets, RoundedCorner.POSITION_TOP_RIGHT,
                         result, false, true);
      applyRoundedCorner(insets, RoundedCorner.POSITION_BOTTOM_LEFT,
                         result, true, false);
      applyRoundedCorner(insets, RoundedCorner.POSITION_BOTTOM_RIGHT,
                         result, false, false);
    }

    return result;
  }

  @Override public void surfaceDestroyed(SurfaceHolder holder) {
    if (rotationListener != null)
      rotationListener.disable();

    surfaceDestroyedNative();
  }

  @Override public void run() {
    final Context context = getContext();

    android.graphics.Rect r = getHolder().getSurfaceFrame();
    DisplayMetrics metrics = new DisplayMetrics();
    /* Physical display size and xdpi/ydpi; getMetrics() can follow reduced
       application window metrics on some devices (XCSoar #1784). */
    ((Activity)context).getWindowManager().getDefaultDisplay()
      .getRealMetrics(metrics);

    try {
      /* Clear the shutdown flag from any previous session so the
         service starts normally */
      context.getSharedPreferences("xcsoar_service", Context.MODE_PRIVATE)
        .edit()
        .remove("app_shutdown")
        .commit();

      /* The foreground service is started from native code via
         startMyService() after the user chooses Fly mode.  In
         Simulator mode the service is not needed. */

      try {
        if (context instanceof Activity)
          applyLaunchIntent((Activity)context, true);

        runNative(context, permissionManager,
                  r.width(), r.height(),
                  metrics.widthPixels, metrics.heightPixels,
                  (int)metrics.xdpi, (int)metrics.ydpi,
                  metrics.densityDpi,
                  Build.PRODUCT);
      } finally {
        /* Set shutdown flag before stopping service so it does not
           restart itself after System.exit() kills the process */
        context.getSharedPreferences("xcsoar_service", Context.MODE_PRIVATE)
          .edit()
          .putBoolean("app_shutdown", true)
          .commit();
        context.stopService(new Intent(context, MyService.class));
      }
    } catch (Exception e) {
      Log.e(TAG, "Initialisation error", e);
      errorHandler.sendMessage(errorHandler.obtainMessage(0, e));
      return;
    }

    quitHandler.sendEmptyMessage(0);
  }

  static native void initNative();
  static native void deinitNative();

  /**
   * Select Fly or Simulator before the startup prompt.
   * {@code mode} is {@code "fly"} or {@code "simulator"}.
   */
  static native void setStartupMode(String mode);
  static native void setReplayFile(String path);

  /** One copy at a time. A newer open drops a copy still running. */
  private static final ExecutorService replayCopy =
    Executors.newSingleThreadExecutor();
  private static int replayGeneration;

  /**
   * Apply a launcher shortcut or an opened IGC file.
   *
   * @param coldStart true before native startup. A running XCSoar
   * ignores the Fly or Simulator extra. An IGC opened then is copied
   * off the main thread and still selects simulator mode.
   */
  static void applyLaunchIntent(Activity activity, boolean coldStart) {
    Intent intent = activity.getIntent();
    if (intent == null)
      return;

    if (Intent.ACTION_VIEW.equals(intent.getAction())) {
      Uri data = intent.getData();
      if (data != null && isIgc(activity, intent, data)) {
        /* Same choice as the Simulator launcher shortcut. */
        setStartupMode("simulator");
        if (coldStart) {
          String path = replayPath(activity, data);
          if (path != null)
            setReplayFile(path);
        } else
          copyReplayAsync(activity, data);
        return;
      }
    }

    if (!coldStart)
      return;

    /* org.xcsoar.startup=simulator|fly, same as -simulator / -fly. */
    String startup = intent.getStringExtra("org.xcsoar.startup");
    if (startup != null && !startup.isEmpty())
      setStartupMode(startup);
  }

  private static void copyReplayAsync(Activity activity, Uri uri) {
    final int generation = ++replayGeneration;
    final Context app = activity.getApplicationContext();
    Toast.makeText(activity, R.string.opening_igc,
                   Toast.LENGTH_SHORT).show();
    replayCopy.execute(() -> {
      String path = replayPath(app, uri);
      if (generation != replayGeneration)
        return;

      if (path != null) {
        setReplayFile(path);
        return;
      }

      new Handler(Looper.getMainLooper()).post(() ->
        Toast.makeText(app, R.string.igc_open_failed,
                       Toast.LENGTH_LONG).show());
    });
  }

  private static boolean isIgc(Context context, Intent intent, Uri data) {
    String type = intent.getType();
    if (type != null) {
      String lower = type.toLowerCase(Locale.US);
      if (lower.equals("application/vnd.fai.igc") ||
          lower.equals("application/x-igc"))
        return true;
    }

    if (endsWithIgc(data.getPath()) || endsWithIgc(data.getLastPathSegment()))
      return true;

    /* MediaStore hands out content://media/.../id with
       application/octet-stream. The filename is the display name. */
    try (Cursor cursor = context.getContentResolver().query(
           data, new String[] { OpenableColumns.DISPLAY_NAME },
           null, null, null)) {
      if (cursor != null && cursor.moveToFirst())
        return endsWithIgc(cursor.getString(0));
    } catch (RuntimeException e) {
      return false;
    }
    return false;
  }

  private static boolean endsWithIgc(String value) {
    return value != null && value.toLowerCase(Locale.US).endsWith(".igc");
  }

  /** A filesystem path, or a copy in the cache named {@code replay.igc}. */
  private static String replayPath(Context context, Uri uri) {
    if ("file".equals(uri.getScheme())) {
      String path = uri.getPath();
      if (path != null && new File(path).isFile())
        return path;
      return null;
    }

    File dest = new File(context.getCacheDir(), "replay.igc");
    try (InputStream in = context.getContentResolver().openInputStream(uri);
         OutputStream out = new FileOutputStream(dest)) {
      if (in == null)
        return null;

      byte[] buffer = new byte[8192];
      int n;
      while ((n = in.read(buffer)) > 0)
        out.write(buffer, 0, n);
    } catch (IOException e) {
      Log.e("XCSoar", "IGC copy failed", e);
      return null;
    }
    return dest.getAbsolutePath();
  }

  /**
   * Show a native permission disclosure dialog on the XCSoar UI
   * thread.  Called from PermissionHelper instead of showing a Java
   * AlertDialog.  When the user responds, calls back to
   * PermissionManager.onDisclosureResult().
   */
  static native void showPermissionDisclosure(String permission);

  /**
   * Notify native code that a permission request completed.
   * Called from PermissionHelper when a permission chain finishes.
   *
   * @param granted true if the permission was granted
   */
  static native void onPermissionResult(boolean granted);

  static native void onConfigurationChangedNative(boolean nightMode);

  /**
   * Called when the physical device orientation changes, to show
   * or refresh the rotate suggestion button.
   */
  static native void onRotationSuggestion();

  /**
   * Delegate to {@link RotationListener#getPhysicalOrientation()}.
   * Called from native code when the rotate button is pressed.
   */
  int getPhysicalOrientation() {
    return rotationListener != null
      ? rotationListener.getPhysicalOrientation() : 0;
  }

  /**
   * How far this view still extends into the system swipe-down band.
   * A view that already starts below the band reports zero.
   */
  int getTopGestureClearance() {
    if (!isShown())
      return 0;

    if (getWindowToken() == null)
      return 0;

    final int[] location = new int[2];
    getLocationOnScreen(location);
    return Math.max(0,
                    edgeTouchFilter.getGestureInsetTop() - location[1]);
  }

  static native String onReceiveXCTrackTask(String data);

  /**
   * Hand the raw text of a scanned QR code to native code, which
   * inspects the URI scheme prefix itself.
   *
   * @return null on success, or a human-readable error message
   */
  static native String onReceiveTaskQRCode(String text);

  /**
   * Open the camera to scan a task QR code.  Called from native code
   * when the pilot picks "Scan QR Code".  The scanner Activity
   * reports its own result, so there is nothing to return here.
   */
  void scanQRCode() {
    final Context ctx = getContext();
    if (ctx instanceof XCSoar) {
      ((XCSoar) ctx).scanQRCode();
    }
  }

  protected native void runNative(Context context,
                                  PermissionManager permissionManager,
                                  int width, int height,
                                  int displayWidth, int displayHeight,
                                  int xdpi, int ydpi, int densityDpi,
                                  String product);

  protected native void resizedNative(int width, int height,
                                      int inset_left, int inset_top,
                                      int inset_right, int inset_bottom,
                                      int shape_left, int shape_top,
                                      int shape_right, int shape_bottom);

  protected native void surfaceDestroyedNative();

  protected native void pauseNative();
  protected native void resumeNative();

  protected native void setBatteryPercent(int level, int plugged);

  protected native void setHapticFeedback(boolean on);

  /**
   * Finds the next power of two.  Used to calculate texture sizes.
   */
  public static int nextPowerOfTwo(int i) {
    int p = 1;
    while (p < i)
      p <<= 1;
    return p;
  }

  public static int validateTextureSize(int i) {
    return textureNonPowerOfTwo
      ? i
      : nextPowerOfTwo(i);
  }

  /**
   * Loads the specified bitmap resource.
   */
  private Bitmap loadResourceBitmap(String name) {
    /* find the resource using the actual package name */
    String packageName = getContext().getPackageName();
    int resourceId = resources.getIdentifier(name, "drawable", packageName);
    if (resourceId == 0) {
      Log.e(TAG, "Resource not found: drawable/" + name + " in package " + packageName);
      return null;
    }

    /* load the Bitmap from the resource */
    BitmapFactory.Options opts = new BitmapFactory.Options();
    opts.inScaled = false;

    try {
      return BitmapFactory.decodeResource(resources, resourceId, opts);
    } catch (IllegalArgumentException e) {
      Log.e(TAG, "Failed to load bitmap", e);
      return null;
    }
  }

  /**
   * Loads an image from filesystem.
   */
  private Bitmap loadFileBitmap(String pathName) {
    /* load the Bitmap from filesystem */
    BitmapFactory.Options opts = new BitmapFactory.Options();
    opts.inScaled = false;

    return BitmapFactory.decodeFile(pathName, opts);
  }

  /**
   * Loads the specified #Bitmap as OpenGL texture.
   *
   * @param alpha expect a GL_ALPHA texture?
   * @param result an array of 5 integers: texture id, width, height,
   * allocated width, allocated height (all output)
   * @return true on success
   */
  private boolean bitmapToTexture(Bitmap bmp, boolean alpha, int[] result) {
    /* pass a copy because bitmapToOpenGL() recycles the given
       Bitmap */
    return BitmapUtil.bitmapToOpenGL(bmp, false, alpha, result);
  }

  private void shareText(String text) {
    Intent send = new Intent();
    send.setAction(Intent.ACTION_SEND);
    send.putExtra(Intent.EXTRA_TEXT, text);
    send.setType("text/plain");

    Intent share = Intent.createChooser(send, null);
    getContext().startActivity(share);
  }

  /**
   * Share one or more files from the XCSoar data directory via the
   * system share sheet (Quick Share / Nearby Share appear as targets).
   *
   * @param relativePaths paths relative to the data directory
   *   (e.g. {@code "logs/foo.igc"}).
   */
  private void shareFiles(String[] relativePaths) {
    if (relativePaths == null || relativePaths.length == 0)
      return;

    final String authority = getContext().getPackageName();
    ArrayList<Uri> uris = new ArrayList<>(relativePaths.length);
    for (String rel : relativePaths) {
      if (rel == null || rel.isEmpty())
        continue;

      Uri uri = new Uri.Builder()
        .scheme("content")
        .authority(authority)
        .encodedPath("/files/" + Uri.encode(rel, "/"))
        .build();
      uris.add(uri);
    }

    if (uris.isEmpty())
      return;

    try {
      Intent send = new Intent();
      if (uris.size() == 1) {
        send.setAction(Intent.ACTION_SEND);
        send.putExtra(Intent.EXTRA_STREAM, uris.get(0));
        String mime = getContext().getContentResolver().getType(uris.get(0));
        send.setType(mime != null ? mime : "application/octet-stream");
      } else {
        send.setAction(Intent.ACTION_SEND_MULTIPLE);
        send.putParcelableArrayListExtra(Intent.EXTRA_STREAM, uris);
        send.setType("*/*");
      }

      ClipData clip = ClipData.newUri(getContext().getContentResolver(),
                                      "XCSoar", uris.get(0));
      for (int i = 1; i < uris.size(); ++i)
        clip.addItem(new ClipData.Item(uris.get(i)));
      send.setClipData(clip);
      send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);

      Intent share = Intent.createChooser(send, null);
      share.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
      getContext().startActivity(share);
    } catch (Exception e) {
      Log.e(TAG, "shareFiles() error", e);
    }
  }

  /**
   * Opens a URL in the default browser.
   */
  private boolean openURL(String url) {
    try {
      Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
      intent.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
      getContext().startActivity(intent);
      return true;
    } catch (Exception e) {
      Log.e(TAG, "openURL('" + url + "') error", e);
      return false;
    }
  }

  /**
   * Opens Android Wi-Fi settings or the connectivity panel.
   */
  private boolean openWifiSettings() {
    try {
      Intent intent;
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
        intent = new Intent(Settings.Panel.ACTION_INTERNET_CONNECTIVITY);
      } else {
        intent = new Intent(Settings.ACTION_WIFI_SETTINGS);
      }

      intent.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
      getContext().startActivity(intent);
      return true;
    } catch (Exception e) {
      Log.e(TAG, "openWifiSettings() error", e);
      return false;
    }
  }

  /**
   * Starts a VIEW intent for a given file
   */
  private void openWaypointFile(int id, String filename) {
    Intent intent = new Intent();
    intent.setAction(Intent.ACTION_VIEW);
    intent.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK +
                    Intent.FLAG_RECEIVER_REPLACE_PENDING);

    try {
      String extension = filename.substring(filename.lastIndexOf(".") + 1);
      MimeTypeMap mime = MimeTypeMap.getSingleton();
      String mimeType = mime.getMimeTypeFromExtension(extension);

      /* this URI is going to be handled by FileProvider */
      Uri uri = new Uri.Builder().scheme("content")
        .authority(getContext().getPackageName())
        .encodedPath("/waypoints/" + id + "/" + Uri.encode(filename))
        .build();

      intent.setDataAndType(uri, mimeType);
      intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);

      getContext().startActivity(intent);
    } catch (Exception e) {
      Log.e(TAG, "NativeView.openFile('" + filename + "') error", e);
    }
  }

  private int getNetState() {
    return NetUtil.getNetState();
  }

  private String getWifiIpAddress() {
    return NetUtil.getWifiIpAddress();
  }

  @Override public boolean onTouchEvent(final MotionEvent event)
  {
    /* the MotionEvent coordinates are supposed to be relative to this
       View, but in fact they are not: they seem to be relative to
       this app's Window; to work around this, we apply an offset;
       this.getXY() (which is usually 0) plus getParent().getXY()
       (which is a FrameLayout with non-zero coordinates unless we're
       in full-screen mode) */
    float offsetX = getX(), offsetY = getY();
    ViewParent _p = getParent();
    if (_p instanceof View) {
      View p = (View)_p;
      offsetX += p.getX();
      offsetY += p.getY();
    }

    edgeTouchFilter.onTouchEvent(event, offsetX, offsetY);
    return true;
  }

  public void onResume() {
    resumeNative();
  }

  public void onPause() {
    pauseNative();
  }

  private static boolean isVolumeKey(int keyCode) {
    return keyCode == KeyEvent.KEYCODE_VOLUME_UP ||
           keyCode == KeyEvent.KEYCODE_VOLUME_DOWN ||
           keyCode == KeyEvent.KEYCODE_VOLUME_MUTE;
  }

  @Override public boolean onKeyDown(int keyCode, final KeyEvent event) {
    if (isVolumeKey(keyCode))
      return false;

    EventBridge.onKeyDown(keyCode);
    return true;
  }

  @Override public boolean onKeyUp(int keyCode, final KeyEvent event) {
    if (isVolumeKey(keyCode))
      return false;

    EventBridge.onKeyUp(keyCode);
    return true;
  }
}
