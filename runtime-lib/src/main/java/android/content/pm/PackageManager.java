package android.content.pm;

import android.content.ComponentName;
import android.content.Intent;

public class PackageManager {
    /** API 33+ int-flag wrapper overloads used by modern AndroidX/Compose code. */
    public static final class PackageInfoFlags {
        private final long mValue;

        private PackageInfoFlags(long value) {
            mValue = value;
        }

        public static PackageInfoFlags of(long value) {
            return new PackageInfoFlags(value);
        }

        public long getValue() {
            return mValue;
        }
    }

    public static final class ApplicationInfoFlags {
        private final long mValue;

        private ApplicationInfoFlags(long value) {
            mValue = value;
        }

        public static ApplicationInfoFlags of(long value) {
            return new ApplicationInfoFlags(value);
        }

        public long getValue() {
            return mValue;
        }
    }

    public static final class ComponentInfoFlags {
        private final long mValue;

        private ComponentInfoFlags(long value) {
            mValue = value;
        }

        public static ComponentInfoFlags of(long value) {
            return new ComponentInfoFlags(value);
        }

        public long getValue() {
            return mValue;
        }
    }

    public static class NameNotFoundException extends Exception {
        public NameNotFoundException() {
        }

        public NameNotFoundException(String name) {
            super(name);
        }
    }

    private static boolean isInstalledPackage(String packageName) {
        if (packageName == null || packageName.isEmpty()) return false;
        if ("android".equals(packageName)) return true;
        String self = android.content.VmIdentity.packageName();
        return self != null && self.equals(packageName);
    }

    public ApplicationInfo getApplicationInfo(String packageName, int flags)
            throws NameNotFoundException {
        if (!isInstalledPackage(packageName)) {
            throw new NameNotFoundException(packageName);
        }
        ApplicationInfo info = new ApplicationInfo();
        info.packageName = packageName;
        info.targetSdkVersion = 35;
        info.minSdkVersion = 31;
        return info;
    }

    public ApplicationInfo getApplicationInfo(String packageName, PackageInfoFlags flags)
            throws NameNotFoundException {
        return getApplicationInfo(packageName, 0);
    }

    public PackageInfo getPackageInfo(String packageName, int flags)
            throws NameNotFoundException {
        if (!isInstalledPackage(packageName)) {
            throw new NameNotFoundException(packageName);
        }
        PackageInfo info = new PackageInfo();
        info.packageName = packageName;
        info.versionName = "1.0";
        info.versionCode = 1;
        info.applicationInfo = getApplicationInfo(packageName, flags);
        return info;
    }

    public PackageInfo getPackageInfo(String packageName, PackageInfoFlags flags)
            throws NameNotFoundException {
        return getPackageInfo(packageName, 0);
    }

    public ApplicationInfo getApplicationInfo(String packageName, ApplicationInfoFlags flags)
            throws NameNotFoundException {
        return getApplicationInfo(packageName, 0);
    }

    public String getInstallerPackageName(String packageName) {
        return null;
    }

    public InstallSourceInfo getInstallSourceInfo(String packageName)
            throws NameNotFoundException {
        if (!isInstalledPackage(packageName)) {
            throw new NameNotFoundException(packageName);
        }
        return new InstallSourceInfo(null, null, null, null,
                InstallSourceInfo.PACKAGE_SOURCE_OTHER);
    }

    /**
     * AOSP PackageManager.getText(packageName, resid, appInfo)：资源面尚未在 VM 接线，
     * 查无即 null（不伪造文案）。
     */
    public CharSequence getText(String packageName, int resid,
                                ApplicationInfo appInfo) {
        return null;
    }

    /**
     * AOSP PackageManager.getXml(packageName, resid, appInfo)：AXML 解析面尚未接线，
     * 查无即 null（PackageItemInfo.loadXmlMetaData 会据此返回 null）。
     */
    public android.content.res.XmlResourceParser getXml(String packageName, int resid,
                                                        ApplicationInfo appInfo) {
        return null;
    }

    public boolean hasSystemFeature(String feature) {
        return false;
    }

    public ActivityInfo getActivityInfo(ComponentName component, int flags)
            throws NameNotFoundException {
        throw new NameNotFoundException(String.valueOf(component));
    }

    public Intent getLaunchIntentForPackage(String packageName) {
        return null;
    }

    public Intent getLeanbackLaunchIntentForPackage(String packageName) {
        return null;
    }

    public ComponentName resolveActivity(Intent intent, int flags) {
        return null;
    }

    public interface OnChecksumsReadyListener {
        void onChecksumsReady(java.util.List<android.content.pm.ApkChecksum> a0);
    }
}
