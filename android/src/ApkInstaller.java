// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

package org.xcsoar;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.os.Build;
import android.util.Log;
import android.widget.Toast;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Arrays;

/**
 * Updating the XCSoar APK published on xcsoar.org.  See
 * src/Android/ApkInstaller.hpp.
 */
public final class ApkInstaller {
  private static final String TAG = "XCSoar";

  /** the package of the APK on xcsoar.org; Play's is another */
  private static final String RELEASE_PACKAGE = "org.xcsoar.foss";

  /**
   * SHA-256 of the certificate which signs the APKs on xcsoar.org
   * ("CN=XCSoar Release, OU=XCSoar Project").  F-Droid and other
   * builds of the same package are signed with other keys.
   */
  private static final String RELEASE_CERTIFICATE_SHA256 =
    "440df45beb7a956720244c5c75679d8f27b45effed96cdfac9d458d325a0b084";

  @SuppressWarnings("deprecation")
  private static final int SIGNING_FLAGS = Build.VERSION.SDK_INT >= 28
    ? PackageManager.GET_SIGNING_CERTIFICATES
    : PackageManager.GET_SIGNATURES;

  /**
   * The certificates which sign the APK of @a info, as
   * PackageManager returns them with SIGNING_FLAGS; null if unknown.
   */
  @SuppressWarnings("deprecation")
  static Signature[] getSigners(PackageInfo info) {
    if (Build.VERSION.SDK_INT >= 28)
      return info.signingInfo != null
        ? info.signingInfo.getApkContentsSigners()
        : null;
    return info.signatures;
  }

  static PackageInfo getOwnPackageInfo(Context context)
    throws PackageManager.NameNotFoundException {
    return context.getPackageManager()
      .getPackageInfo(context.getPackageName(), SIGNING_FLAGS);
  }

  private static String sha256(byte[] data)
    throws NoSuchAlgorithmException {
    StringBuilder hex = new StringBuilder();
    for (byte b : MessageDigest.getInstance("SHA-256").digest(data))
      hex.append(String.format("%02x", b));
    return hex.toString();
  }

  /**
   * Is this XCSoar the APK published on xcsoar.org: its package,
   * signed only with the XCSoar release key?
   */
  public static boolean isReleaseBuild(Context context) throws Exception {
    if (!RELEASE_PACKAGE.equals(context.getPackageName()))
      return false;

    Signature[] signers = getSigners(getOwnPackageInfo(context));
    return signers != null && signers.length == 1 &&
      RELEASE_CERTIFICATE_SHA256.equals(sha256(signers[0].toByteArray()));
  }

  @SuppressWarnings("deprecation")
  private static long getVersionCode(PackageInfo info) {
    return Build.VERSION.SDK_INT >= 28
      ? info.getLongVersionCode()
      : info.versionCode;
  }

  /**
   * Check the APK at @a path before Android's installer is asked: it
   * must be this app, signed with the same certificates, with a
   * higher version code, so the pilot is never asked to confirm an
   * APK which Android would refuse.
   *
   * @return its version name
   */
  public static String getVersionName(Context context, String path)
    throws Exception {
    PackageInfo own = getOwnPackageInfo(context);
    PackageInfo apk = context.getPackageManager()
      .getPackageArchiveInfo(path, SIGNING_FLAGS);
    if (apk == null)
      throw new IOException("The download is not an APK");

    if (!own.packageName.equals(apk.packageName))
      throw new IOException("The APK is not this XCSoar");

    Signature[] signers = getSigners(apk);
    if (signers == null || !Arrays.equals(signers, getSigners(own)))
      throw new IOException("The APK is not signed like this XCSoar");

    if (getVersionCode(apk) <= getVersionCode(own) || apk.versionName == null)
      throw new IOException("The APK is not newer than this XCSoar");

    return apk.versionName;
  }

  /**
   * Copy the APK at @a path into an install session of Android's
   * PackageInstaller and commit it; Android then asks the user and
   * replaces this app.  The file may be deleted when this returns.
   */
  public static void install(Context context, String path)
    throws IOException {
    PackageInstaller installer =
      context.getPackageManager().getPackageInstaller();

    /* a session which the user left without a decision would stay */
    for (PackageInstaller.SessionInfo old : installer.getMySessions())
      installer.abandonSession(old.getSessionId());

    PackageInstaller.SessionParams params =
      new PackageInstaller.SessionParams(
        PackageInstaller.SessionParams.MODE_FULL_INSTALL);
    params.setAppPackageName(context.getPackageName());

    File file = new File(path);
    int id = installer.createSession(params);
    try (PackageInstaller.Session session = installer.openSession(id)) {
      try (InputStream input = new FileInputStream(file);
           OutputStream output =
             session.openWrite("base.apk", 0, file.length())) {
        byte[] buffer = new byte[65536];
        int n;
        while ((n = input.read(buffer)) > 0)
          output.write(buffer, 0, n);
        session.fsync(output);
      }

      int flags = PendingIntent.FLAG_UPDATE_CURRENT;
      if (Build.VERSION.SDK_INT >= 31)
        /* PackageInstaller adds the result to the intent */
        flags |= PendingIntent.FLAG_MUTABLE;
      Intent result = new Intent(context, Result.class);
      session.commit(PendingIntent.getBroadcast(context, id, result, flags)
                     .getIntentSender());
    } catch (IOException | RuntimeException e) {
      installer.abandonSession(id);
      throw e;
    }
  }

  private static final String UPDATE_CHANNEL_ID = "software_update";
  private static final int UPDATE_NOTIFICATION_ID = 2;

  /**
   * Tell the pilot that the new version is installed: Android has
   * stopped XCSoar to replace it, and does not let an app start itself
   * from the background (Android 10), so a tap on this notification
   * starts the new version.  Nothing is shown if the pilot has not
   * allowed notifications.
   */
  private static void showInstalledNotification(Context context) {
    NotificationManager manager = (NotificationManager)
      context.getSystemService(Context.NOTIFICATION_SERVICE);
    if (manager == null ||
        (Build.VERSION.SDK_INT >= 24 && !manager.areNotificationsEnabled()))
      return;

    Intent launch = context.getPackageManager()
      .getLaunchIntentForPackage(context.getPackageName());
    if (launch == null)
      return;

    if (Build.VERSION.SDK_INT >= 26)
      manager.createNotificationChannel(new NotificationChannel(
        UPDATE_CHANNEL_ID,
        context.getString(R.string.update_notification_channel),
        NotificationManager.IMPORTANCE_DEFAULT));

    CharSequence name = context.getApplicationInfo()
      .loadLabel(context.getPackageManager());
    Notification.Builder builder = Build.VERSION.SDK_INT >= 26
      ? new Notification.Builder(context, UPDATE_CHANNEL_ID)
      : new Notification.Builder(context);
    int flags = PendingIntent.FLAG_UPDATE_CURRENT;
    if (Build.VERSION.SDK_INT >= 23)
      flags |= PendingIntent.FLAG_IMMUTABLE;
    builder.setSmallIcon(R.drawable.notification_icon)
      .setContentTitle(context.getString(R.string.update_installed, name))
      .setContentText(context.getString(R.string.update_open, name))
      .setContentIntent(PendingIntent.getActivity(context, 0, launch,
                                                  flags))
      .setAutoCancel(true);

    try {
      manager.notify(UPDATE_NOTIFICATION_ID, builder.build());
    } catch (SecurityException e) {
      /* notifications were switched off meanwhile */
      Log.w(TAG, "Failed to show the update notification", e);
    }
  }

  /**
   * Receives the progress of an install session: shows Android's
   * confirmation, and reports a failure.
   */
  public static final class Result extends BroadcastReceiver {
    @Override
    @SuppressWarnings("deprecation")
    public void onReceive(Context context, Intent intent) {
      int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS,
                                      PackageInstaller.STATUS_FAILURE);
      switch (status) {
      case PackageInstaller.STATUS_PENDING_USER_ACTION:
        Intent confirm = intent.getParcelableExtra(Intent.EXTRA_INTENT);
        if (confirm != null) {
          confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
          context.startActivity(confirm);
        }
        break;

      case PackageInstaller.STATUS_SUCCESS:
        showInstalledNotification(context);
        break;

      case PackageInstaller.STATUS_FAILURE_ABORTED:
        /* the user declined */
        break;

      default:
        String message =
          intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
        Log.e(TAG, "APK installation failed: " + status + " " + message);
        Toast.makeText(context,
                       context.getString(R.string.app_name) + ": " +
                       (message != null ? message : "error " + status),
                       Toast.LENGTH_LONG).show();
        break;
      }
    }
  }
}
