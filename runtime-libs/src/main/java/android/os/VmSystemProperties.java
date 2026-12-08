package android.os;

/** Host property table seam. */
public final class VmSystemProperties {
    private VmSystemProperties() {
    }

    public static native String get(String key, String defaultValue);
    public static native int getInt(String key, int defaultValue);
    public static native long getLong(String key, long defaultValue);
    public static native boolean getBoolean(String key, boolean defaultValue);
    public static native void set(String key, String value);
}
