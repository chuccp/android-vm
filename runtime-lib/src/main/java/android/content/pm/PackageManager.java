package android.content.pm;

import android.content.ComponentName;
import android.content.Intent;

public class PackageManager {
    public static final String FEATURE_AUDIO_LOW_LATENCY = "android.hardware.audio.low_latency";
    public static final String FEATURE_BLUETOOTH = "android.hardware.bluetooth";
    public static final String FEATURE_BLUETOOTH_LE = "android.hardware.bluetooth_le";
    public static final String FEATURE_CAMERA = "android.hardware.camera";
    public static final String FEATURE_CAMERA_ANY = "android.hardware.camera.any";
    public static final String FEATURE_CAMERA_AUTOFOCUS = "android.hardware.camera.autofocus";
    public static final String FEATURE_CAMERA_FLASH = "android.hardware.camera.flash";
    public static final String FEATURE_CAMERA_FRONT = "android.hardware.camera.front";
    public static final String FEATURE_LOCATION = "android.hardware.location";
    public static final String FEATURE_LOCATION_GPS = "android.hardware.location.gps";
    public static final String FEATURE_LOCATION_NETWORK = "android.hardware.location.network";
    public static final String FEATURE_MICROPHONE = "android.hardware.microphone";
    public static final String FEATURE_NFC = "android.hardware.nfc";
    public static final String FEATURE_NFC_HOST_CARD_EMULATION = "android.hardware.nfc.hce";
    public static final String FEATURE_SENSOR_ACCELEROMETER = "android.hardware.sensor.accelerometer";
    public static final String FEATURE_SENSOR_GYROSCOPE = "android.hardware.sensor.gyroscope";
    public static final String FEATURE_SENSOR_LIGHT = "android.hardware.sensor.light";
    public static final String FEATURE_SENSOR_PROXIMITY = "android.hardware.sensor.proximity";
    public static final String FEATURE_TELEPHONY = "android.hardware.telephony";
    public static final String FEATURE_TELEPHONY_CDMA = "android.hardware.telephony.cdma";
    public static final String FEATURE_TELEPHONY_GSM = "android.hardware.telephony.gsm";
    public static final String FEATURE_TOUCHSCREEN = "android.hardware.touchscreen";
    public static final String FEATURE_TOUCHSCREEN_MULTITOUCH = "android.hardware.touchscreen.multitouch";
    public static final String FEATURE_USB_ACCESSORY = "android.hardware.usb.accessory";
    public static final String FEATURE_USB_HOST = "android.hardware.usb.host";
    public static final String FEATURE_WIFI = "android.hardware.wifi";
    public static final String FEATURE_WIFI_DIRECT = "android.hardware.wifi.direct";
    public static final String FEATURE_WIFI_P2P = FEATURE_WIFI_DIRECT;

    /** AOSP 隐藏字段：部分系统库通过 JNI 读取。 */
    public IPackageManager mPM;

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
        if (component == null) {
            throw new NullPointerException("component");
        }
        ActivityInfo info = android.content.VmIdentity.getActivityInfo(component, flags);
        if (info == null) {
            throw new NameNotFoundException(component.toString());
        }
        return info;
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
