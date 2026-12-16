package android.os;

import java.util.HashMap;

/**
 * Guest-side SystemProperties backed by a small in-process property table.
 *
 * <p>Properties that are part of the Android build identity are seeded from
 * {@link Build}; unknown keys fall back to the caller-provided default.
 */
public class SystemProperties {
    private static final HashMap<String, String> sValues = new HashMap<String, String>();

    static {
        sValues.put("ro.build.version.sdk", Integer.toString(Build.VERSION.SDK_INT));
        sValues.put("ro.build.version.release", Build.VERSION.RELEASE);
        sValues.put("ro.build.version.codename", Build.VERSION.CODENAME);
                sValues.put("ro.build.type", Build.TYPE);
        sValues.put("ro.build.tags", Build.TAGS);
        sValues.put("ro.product.brand", Build.BRAND);
        sValues.put("ro.product.manufacturer", Build.MANUFACTURER);
        sValues.put("ro.product.model", Build.MODEL);
        sValues.put("ro.product.device", Build.DEVICE);
        sValues.put("ro.product.name", Build.PRODUCT);
        sValues.put("ro.hardware", Build.HARDWARE);
        if (Build.SUPPORTED_ABIS != null && Build.SUPPORTED_ABIS.length > 0) {
            sValues.put("ro.product.cpu.abi", Build.SUPPORTED_ABIS[0]);
        }
    }

    private SystemProperties() {
    }

    public static String get(String key) {
        return get(key, "");
    }

    public static String get(String key, String def) {
        if (key == null) return def;
        String value = sValues.get(key);
        return value != null ? value : def;
    }

    public static int getInt(String key, int def) {
        String value = get(key, null);
        if (value == null) return def;
        try {
            return Integer.parseInt(value);
        } catch (NumberFormatException ignored) {
            return def;
        }
    }

    public static long getLong(String key, long def) {
        String value = get(key, null);
        if (value == null) return def;
        try {
            return Long.parseLong(value);
        } catch (NumberFormatException ignored) {
            return def;
        }
    }

    public static boolean getBoolean(String key, boolean def) {
        String value = get(key, null);
        if (value == null) return def;
        if ("1".equals(value) || "true".equalsIgnoreCase(value)
                || "y".equalsIgnoreCase(value) || "yes".equalsIgnoreCase(value)
                || "on".equalsIgnoreCase(value)) {
            return true;
        }
        if ("0".equals(value) || "false".equalsIgnoreCase(value)
                || "n".equalsIgnoreCase(value) || "no".equalsIgnoreCase(value)
                || "off".equalsIgnoreCase(value)) {
            return false;
        }
        return def;
    }

    public static void set(String key, String value) {
        if (key == null) return;
        synchronized (sValues) {
            if (value == null) sValues.remove(key);
            else sValues.put(key, value);
        }
    }

    public static void addChangeCallback(Runnable callback) {
        // No asynchronous property-change source in the VM.
    }
}