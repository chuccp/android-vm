package android.content.res.loader;

import android.content.res.AssetManager;
import android.os.ParcelFileDescriptor;
import java.io.IOException;

/** 资源提供者（AOSP android.content.res.loader.ResourcesProvider 兼容面）。 */
public class ResourcesProvider implements AutoCloseable {
    private final String mApkPath;

    private ResourcesProvider(String apkPath) {
        mApkPath = apkPath;
    }

    public static ResourcesProvider loadFromApk(ParcelFileDescriptor apk) throws IOException {
        if (apk == null) throw new IOException("null apk");
        String path = null;
        try {
            int fd = apk.getFd();
            if (fd >= 0) {
                String link = android.system.Os.readlink("/proc/self/fd/" + fd);
                if (link != null && link.length() > 0) path = link;
            }
        } catch (Throwable ignored) {
        }
        return new ResourcesProvider(path);
    }

    public static ResourcesProvider loadFromApk(ParcelFileDescriptor apk, String assetPath)
            throws IOException {
        return loadFromApk(apk);
    }

    public static ResourcesProvider loadFromAssetManager(AssetManager assets)
            throws IOException {
        return new ResourcesProvider(null);
    }

    public static ResourcesProvider loadFromAssetManager(AssetManager assets, String assetPath)
            throws IOException {
        return new ResourcesProvider(null);
    }

    public static ResourcesProvider loadFromTable(ParcelFileDescriptor table)
            throws IOException {
        return new ResourcesProvider(null);
    }

    public static ResourcesProvider empty(AssetManager assets) {
        return new ResourcesProvider(null);
    }

    public String getApkPath() {
        return mApkPath;
    }

    public void close() {
    }
}
