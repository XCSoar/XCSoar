// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

package org.xcsoar;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.os.Build;

import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;

/**
 * Updating the XCSoar APK published on xcsoar.org.  See
 * src/Android/ApkInstaller.hpp.
 */
public final class ApkInstaller {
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
}
