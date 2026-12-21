package android.content.pm;

import android.content.ComponentName;
import android.content.Intent;

public class PackageManager {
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
