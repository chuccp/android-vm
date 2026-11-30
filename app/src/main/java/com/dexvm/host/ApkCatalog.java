package com.dexvm.host;

import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

/** Persisted APK catalog and SAF import boundary. */
final class ApkCatalog {
    private final Context context;

    ApkCatalog(Context context) {
        this.context = context;
    }

    File appsDir() {
        File dir = new File(context.getFilesDir(), "apps");
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    List<ApkEntry> scan() {
        List<ApkEntry> result = new ArrayList<>();
        File[] files = appsDir().listFiles((dir, name) -> name.endsWith(".apk"));
        if (files == null) return result;
        Arrays.sort(files);
        for (File apk : files) result.add(describe(apk));
        return result;
    }

    String importFromUri(Uri uri) {
        String display = "imported.apk";
        try {
            try (Cursor cursor = context.getContentResolver()
                    .query(uri, null, null, null, null)) {
                if (cursor != null && cursor.moveToFirst()) {
                    int index = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                    if (index >= 0) {
                        String name = cursor.getString(index);
                        if (name != null && !name.isEmpty()) display = name;
                    }
                }
            }
        } catch (Throwable ignored) {
        }
        String base = display.replaceAll("[^A-Za-z0-9._-]", "_");
        if (!base.toLowerCase(Locale.ROOT).endsWith(".apk")) base += ".apk";
        File output = new File(appsDir(), base);
        int suffix = 1;
        while (output.exists()) {
            output = new File(appsDir(),
                    base.replaceFirst("\\.apk$", "") + "-" + suffix + ".apk");
            suffix++;
        }
        try (InputStream in = context.getContentResolver().openInputStream(uri);
             OutputStream out = new FileOutputStream(output)) {
            if (in == null) return "导入失败: 无法读取文件";
            byte[] buffer = new byte[64 * 1024];
            int count;
            while ((count = in.read(buffer)) > 0) out.write(buffer, 0, count);
            return "已导入 " + output.getName();
        } catch (Throwable t) {
            output.delete();
            return "导入失败: " + t;
        }
    }

    File findByNamePart(String part) {
        File[] files = appsDir().listFiles((dir, name) ->
                name.toLowerCase(Locale.ROOT).contains(part) && name.endsWith(".apk"));
        if (files != null && files.length > 0) return files[0];
        File legacy = new File(context.getFilesDir(), "zhihu.apk");
        return legacy.exists() ? legacy : null;
    }

    private ApkEntry describe(File apk) {
        ApkEntry entry = new ApkEntry(apk);
        try {
            android.content.pm.PackageManager manager = context.getPackageManager();
            android.content.pm.PackageInfo info =
                    manager.getPackageArchiveInfo(apk.getAbsolutePath(), 0);
            if (info != null && info.applicationInfo != null) {
                info.applicationInfo.sourceDir = apk.getAbsolutePath();
                info.applicationInfo.publicSourceDir = apk.getAbsolutePath();
                CharSequence label = manager.getApplicationLabel(info.applicationInfo);
                if (label != null && label.length() > 0) entry.label = label.toString();
                try {
                    entry.icon = manager.getApplicationIcon(info.applicationInfo);
                } catch (Throwable ignored) {
                }
            }
        } catch (Throwable ignored) {
        }
        return entry;
    }
}
