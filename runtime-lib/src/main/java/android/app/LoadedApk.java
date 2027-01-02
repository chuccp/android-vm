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
    // AOSP LoadedApk 核心字段：顶层 Application 与包信息（加固壳会经 JNI
    // 在 ContextImpl.mPackageInfo 上替换 mApplication 来切换真实 Application）
    public Application mApplication;
    public android.content.pm.ApplicationInfo mApplicationInfo;
    public AppComponentFactory mAppComponentFactory;
    public String mPackageName;

    public LoadedApk() {
        mClassLoader = VmClassLoader.get();
    }

    /** AOSP LoadedApk.getClassLoader()：返回应用类加载器。 */
    public ClassLoader getClassLoader() {
        if (mClassLoader == null) mClassLoader = VmClassLoader.get();
        return mClassLoader;
    }
}