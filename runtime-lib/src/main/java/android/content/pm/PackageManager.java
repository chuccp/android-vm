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

    public ApplicationInfo getApplicationInfo(String packageName, int flags)
            throws NameNotFoundException {
        ApplicationInfo info = new ApplicationInfo();
        info.packageName = packageName;
        info.targetSdkVersion = 35;
        info.minSdkVersion = 31;
        return info;
    }

    public PackageInfo getPackageInfo(String packageName, int flags)
            throws NameNotFoundException {
        PackageInfo info = new PackageInfo();
        info.packageName = packageName;
        info.versionName = "1.0";
        info.versionCode = 1;
        info.applicationInfo = getApplicationInfo(packageName, flags);
        return info;
    }

    public boolean hasSystemFeature(String feature) {
        return false;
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
}
