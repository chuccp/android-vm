package com.nestvm.host.catalog;

import android.content.Context;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.CopyOnWriteArrayList;

/** Persisted APK catalog; writes are entered by the local MCP install tool. */
public final class ApkCatalog {
    public static final class ImportResult {
        public final File file;
        public final String message;

        public ImportResult(File file, String message) {
            this.file = file;
            this.message = message;
        }
    }

    private final Context context;
    private final CopyOnWriteArrayList<Runnable> changeListeners =
            new CopyOnWriteArrayList<>();

    public ApkCatalog(Context context) {
        this.context = context;
    }

    public File appsDir() {
        File dir = new File(context.getFilesDir(), "apps");
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    public void addChangeListener(Runnable listener) {
        if (listener != null) changeListeners.addIfAbsent(listener);
    }

    public void removeChangeListener(Runnable listener) {
        if (listener != null) changeListeners.remove(listener);
    }

    public List<ApkEntry> scan() {
        List<ApkEntry> result = new ArrayList<>();
        File[] files = appsDir().listFiles((dir, name) -> name.endsWith(".apk"));
        if (files == null) return result;
        Arrays.sort(files);
        for (File apk : files) result.add(describe(apk));
        return result;
    }

    public ImportResult importFromFile(File source, String displayName) {
        if (source == null || !source.isFile()) {
            return new ImportResult(null, "导入失败: 文件不存在");
        }
        String display = displayName;
        if (display == null || display.isEmpty()) display = source.getName();
        try (InputStream in = new java.io.FileInputStream(source)) {
            return importStream(in, display);
        } catch (Throwable t) {
            return new ImportResult(null, "导入失败: " + t);
        }
    }

    public ImportResult replaceFromFile(File source, File target) {
        if (source == null || !source.isFile()) {
            return new ImportResult(null, "替换失败: 文件不存在");
        }
        if (target == null || !target.isFile()) {
            return new ImportResult(null, "替换失败: 目标文件不存在");
        }
        Path temporary = null;
        try {
            temporary = Files.createTempFile(appsDir().toPath(), ".replace-", ".tmp");
            try (InputStream in = new java.io.FileInputStream(source);
                 OutputStream out = Files.newOutputStream(temporary)) {
                byte[] buffer = new byte[64 * 1024];
                int count;
                while ((count = in.read(buffer)) > 0) out.write(buffer, 0, count);
            }
            try {
                Files.move(temporary, target.toPath(),
                        StandardCopyOption.ATOMIC_MOVE,
                        StandardCopyOption.REPLACE_EXISTING);
            } catch (java.nio.file.AtomicMoveNotSupportedException unsupported) {
                Files.move(temporary, target.toPath(),
                        StandardCopyOption.REPLACE_EXISTING);
            }
            notifyChanged();
            return new ImportResult(target, "已替换 " + target.getName());
        } catch (Throwable error) {
            return new ImportResult(null, "替换失败: " + error);
        } finally {
            if (temporary != null) {
                try {
                    Files.deleteIfExists(temporary);
                } catch (Throwable ignored) {
                }
            }
        }
    }

    private ImportResult importStream(InputStream in, String display) {
        String base = display.replaceAll("[^A-Za-z0-9._-]", "_");
        if (!base.toLowerCase(Locale.ROOT).endsWith(".apk")) base += ".apk";
        File output = new File(appsDir(), base);
        int suffix = 1;
        while (output.exists()) {
            output = new File(appsDir(),
                    base.replaceFirst("\\.apk$", "") + "-" + suffix + ".apk");
            suffix++;
        }
        try (OutputStream out = new FileOutputStream(output)) {
            if (in == null) return new ImportResult(null, "导入失败: 无法读取文件");
            byte[] buffer = new byte[64 * 1024];
            int count;
            while ((count = in.read(buffer)) > 0) out.write(buffer, 0, count);
        } catch (Throwable t) {
            output.delete();
            return new ImportResult(null, "导入失败: " + t);
        }
        notifyChanged();
        return new ImportResult(output, "已导入 " + output.getName());
    }

    public boolean remove(ApkEntry entry) {
        if (entry == null || entry.apk == null || !entry.apk.delete()) return false;
        notifyChanged();
        return true;
    }

    public ApkEntry entry(File apk) {
        return describe(apk);
    }

    public File findByNamePart(String part) {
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
                entry.packageName = info.packageName == null ? "" : info.packageName;
                entry.versionName = info.versionName == null ? "" : info.versionName;
                entry.versionCode = info.getLongVersionCode();
                entry.processName = info.applicationInfo.processName == null
                        ? entry.packageName : info.applicationInfo.processName;
                entry.uid = info.applicationInfo.uid;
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

    public ApkEntry findByPackage(String packageName) {
        if (packageName == null || packageName.isEmpty()) return null;
        for (ApkEntry entry : scan()) {
            if (packageName.equals(entry.packageName)
                    || packageName.equals(entry.processName)) return entry;
        }
        return null;
    }

    private void notifyChanged() {
        for (Runnable listener : changeListeners) {
            try {
                listener.run();
            } catch (Throwable ignored) {
                // A detached UI must not fail an otherwise successful catalog write.
            }
        }
    }
}
