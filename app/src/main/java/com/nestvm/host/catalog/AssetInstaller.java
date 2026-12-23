package com.nestvm.host.catalog;

import android.content.Context;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/** Materializes packaged assets into app files, reusing them until the app updates. */
public final class AssetInstaller {
    private AssetInstaller() {
    }

    public static synchronized String install(Context context, String name) throws Exception {
        File output = new File(context.getFilesDir(), name);
        File stamp = new File(context.getFilesDir(), name + ".stamp");
        long packageStamp = -1;
        try {
            packageStamp = context.getPackageManager()
                    .getPackageInfo(context.getPackageName(), 0).lastUpdateTime;
        } catch (Throwable ignored) {
        }
        if (packageStamp > 0 && output.isFile() && output.length() > 0
                && stamp.isFile()) {
            try (InputStream in = new FileInputStream(stamp)) {
                byte[] raw = new byte[64];
                int count = in.read(raw);
                if (count > 0 && Long.parseLong(
                        new String(raw, 0, count).trim()) == packageStamp) {
                    return output.getAbsolutePath();
                }
            } catch (Throwable ignored) {
            }
        }
        try (InputStream in = context.getAssets().open(name);
             OutputStream out = new FileOutputStream(output)) {
            byte[] buffer = new byte[8192];
            int count;
            while ((count = in.read(buffer)) > 0) {
                out.write(buffer, 0, count);
            }
        }
        if (packageStamp > 0) {
            try (OutputStream out = new FileOutputStream(stamp)) {
                out.write(Long.toString(packageStamp).getBytes("US-ASCII"));
            } catch (Throwable ignored) {
            }
        }
        return output.getAbsolutePath();
    }
}
