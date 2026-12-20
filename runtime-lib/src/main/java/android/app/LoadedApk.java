package android.app;

import android.content.VmClassLoader;

/**
 * Minimal AOSP LoadedApk projection: holds the application ClassLoader.
 *
 * <p>Framework/app code commonly reflects {@code ContextImpl.mPackageInfo ->
 * LoadedApk.mClassLoader}. Keeping this field as the single source of truth
 * mirrors AOSP ContextImpl.getClassLoader()/ActivityThread class loading.
 */
public class LoadedApk {
    public ClassLoader mClassLoader;

    public LoadedApk() {
        mClassLoader = VmClassLoader.get();
    }
}