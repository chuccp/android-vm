package android.os;

/** Android property facade over the host property seam. */
public class SystemProperties {
    public static String get(String key) {
        return VmSystemProperties.get(key, "");
    }

    public static String get(String key, String defaultValue) {
        return VmSystemProperties.get(key, defaultValue);
    }

    public static int getInt(String key, int defaultValue) {
        return VmSystemProperties.getInt(key, defaultValue);
    }

    public static long getLong(String key, long defaultValue) {
        return VmSystemProperties.getLong(key, defaultValue);
    }

    public static boolean getBoolean(String key, boolean defaultValue) {
        return VmSystemProperties.getBoolean(key, defaultValue);
    }

    public static void set(String key, String value) {
        VmSystemProperties.set(key, value);
    }
}
