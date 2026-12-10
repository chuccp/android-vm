package com.dexvm.host.viewlib;

import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

/** Bridge helper that materializes the standalone host-view-pack APK asset. */
public final class HostClassSource {
    private static final String PACKAGE = "com.dexvm.host.viewpack";
    private static final String ASSET = "host-view-pack.apk";

    private HostClassSource() {
    }

    public static String prepare(Context context) throws IOException {
        try {
            ApplicationInfo installed = context.getPackageManager()
                    .getApplicationInfo(PACKAGE, 0);
            if (installed.sourceDir != null && !installed.sourceDir.isEmpty()) {
                return installed.sourceDir;
            }
        } catch (PackageManager.NameNotFoundException ignored) {
            // Fall back to the bundled pack for a self-contained debug install.
        }
        File dir = new File(context.getFilesDir(), "host-class-overlay");
        if (!dir.isDirectory() && !dir.mkdirs()) {
            throw new IOException("cannot create " + dir);
        }
        File target = new File(dir, ASSET);
        File temporary = new File(dir, ASSET + ".tmp");
        try (InputStream input = context.getAssets().open(ASSET);
             FileOutputStream output = new FileOutputStream(temporary)) {
            byte[] buffer = new byte[16 * 1024];
            int read;
            while ((read = input.read(buffer)) >= 0) {
                if (read > 0) output.write(buffer, 0, read);
            }
        }
        if (target.exists() && !target.delete()) {
            throw new IOException("cannot replace " + target);
        }
        if (!temporary.renameTo(target)) {
            throw new IOException("cannot finalize " + target);
        }
        return target.getAbsolutePath();
    }
}
