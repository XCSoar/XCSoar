// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

package org.xcsoar;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.widget.Toast;

/**
 * Launcher shortcut. Opens the system file manager on the XCSoar
 * documents root and does not start the flight UI.
 */
public class BrowseDataActivity extends Activity {
  private static final String[] DOCUMENTS_UI = {
    "com.google.android.documentsui",
    "com.android.documentsui",
  };

  @Override
  protected void onCreate(Bundle savedInstanceState) {
    super.onCreate(savedInstanceState);

    Uri root = DocumentsContract.buildRootUri(
        getPackageName() + ".allfiles", "RootId");
    Intent view = new Intent(Intent.ACTION_VIEW);
    view.setDataAndType(root, DocumentsContract.Root.MIME_TYPE_ITEM);
    view.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                  | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                  | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION
                  | Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);

    if (!startDocumentsUi(view)) {
      Toast.makeText(this, R.string.no_file_manager,
                     Toast.LENGTH_LONG).show();
    }
    finish();
  }

  private boolean startDocumentsUi(Intent view) {
    for (String pkg : DOCUMENTS_UI) {
      Intent attempt = new Intent(view);
      attempt.setPackage(pkg);
      try {
        startActivity(attempt);
        return true;
      } catch (ActivityNotFoundException ignored) {
      }
    }

    try {
      startActivity(view);
      return true;
    } catch (ActivityNotFoundException ignored) {
      return false;
    }
  }
}
