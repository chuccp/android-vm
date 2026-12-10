package com.dexvm.host.scene;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.Enumeration;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** Resolves guest android.resource video URIs to playable host files. */
public final class UiBridgeMediaResolver {
    private static final String TAG = "DexVmUiBridge";

    private final Context context;
    private final String apkPath;

    public UiBridgeMediaResolver(Context context, String apkPath) {
        this.context = context;
        this.apkPath = apkPath;
    }

    public String resolve(String source) {
        if (!source.startsWith("android.resource://")) return source;
        String rest = source.substring("android.resource://".length());
        String[] parts = rest.split("/");
        if (parts.length < 3) return null;
        String entryPrefix = "res/" + parts[1] + "/" + parts[2];
        File output = new File(context.getCacheDir(), "bridge-media/" + parts[2] + ".bin");
        if (output.exists() && output.length() > 0) return output.getAbsolutePath();
        if (apkPath == null) return null;
        try (ZipFile zip = new ZipFile(apkPath)) {
            Enumeration<? extends ZipEntry> entries = zip.entries();
            while (entries.hasMoreElements()) {
                ZipEntry entry = entries.nextElement();
                String name = entry.getName();
                if (!name.equals(entryPrefix) && !name.startsWith(entryPrefix + ".")) continue;
                File parent = output.getParentFile();
                if (parent != null) parent.mkdirs();
                try (InputStream in = zip.getInputStream(entry);
                     FileOutputStream out = new FileOutputStream(output)) {
                    byte[] buffer = new byte[64 * 1024];
                    int count;
                    while ((count = in.read(buffer)) > 0) out.write(buffer, 0, count);
                }
                return output.getAbsolutePath();
            }
        } catch (Throwable t) {
            Log.w(TAG, "video extract failed: " + source, t);
        }
        return null;
    }
}
