package com.nestvm.host.settings;

import android.content.Context;
import android.content.SharedPreferences;

import java.util.Locale;

/** Host-side persisted settings for the virtual environment. */
public final class VmSettings {
    /** 空标签表示跟随宿主系统语言。 */
    public static final String FOLLOW_SYSTEM = "";

    public static final String[][] LANGUAGES = {
            {FOLLOW_SYSTEM, "跟随系统"},
            {"zh-CN", "简体中文"},
            {"zh-TW", "繁體中文"},
            {"en-US", "English"},
            {"ja-JP", "日本語"},
            {"ko-KR", "한국어"},
    };

    public static final String DEFAULT_VM_MAC = "02:00:00:00:00:00";

    private static final String PREFS_NAME = "nestvm_settings";
    private static final String KEY_LOCALE = "vm_locale";
    private static final String KEY_CUSTOM_MAC = "vm_custom_mac";
    private static final String KEY_DEBUG_MODE = "vm_debug_mode";

    private static final String KEY_LOCATION_ENABLED = "vm_location_enabled";
    private static final String KEY_LOCATION_PROVIDER = "vm_location_provider";
    private static final String KEY_LOCATION_LATITUDE = "vm_location_latitude";
    private static final String KEY_LOCATION_LONGITUDE = "vm_location_longitude";
    private static final String KEY_LOCATION_ALTITUDE = "vm_location_altitude";
    private static final String KEY_LOCATION_ACCURACY = "vm_location_accuracy";
    private static final String KEY_LOCATION_TIME = "vm_location_time";

    private VmSettings() {
    }

    private static SharedPreferences prefs(Context context) {
        return context.getApplicationContext()
                .getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
    }

    public static String getLocaleTag(Context context) {
        String tag = prefs(context).getString(KEY_LOCALE, FOLLOW_SYSTEM);
        return tag == null ? FOLLOW_SYSTEM : tag;
    }

    public static void setLocaleTag(Context context, String tag) {
        prefs(context).edit()
                .putString(KEY_LOCALE, tag == null ? FOLLOW_SYSTEM : tag)
                .apply();
    }

    /** 调试模式：开启后打开 guest 应用时显示内存/CPU 透明浮窗。 */
    public static boolean isDebugModeEnabled(Context context) {
        return prefs(context).getBoolean(KEY_DEBUG_MODE, false);
    }

    public static void setDebugModeEnabled(Context context, boolean enabled) {
        prefs(context).edit().putBoolean(KEY_DEBUG_MODE, enabled).apply();
    }

    /** 自定义 VM MAC；空串表示未自定义，使用默认 MAC。 */
    public static String getCustomMac(Context context) {
        String raw = prefs(context).getString(KEY_CUSTOM_MAC, "");
        String normalized = normalizeMac(raw);
        return normalized == null ? "" : normalized;
    }

    public static void setCustomMac(Context context, String mac) {
        String normalized = normalizeMac(mac);
        prefs(context).edit()
                .putString(KEY_CUSTOM_MAC, normalized == null ? "" : normalized)
                .apply();
    }

    /** VM 内应用最终读取到的 MAC 地址（自定义优先，否则默认）。 */
    public static String effectiveVmMac(Context context) {
        String custom = getCustomMac(context);
        return custom.isEmpty() ? DEFAULT_VM_MAC : custom;
    }

    /** VM 位置信息覆盖值；null / 空串表示跟随宿主实际值。 */
    public static final class LocationOverrides {
        public final Boolean enabled;
        public final String provider;
        public final Double latitude;
        public final Double longitude;
        public final Double altitude;
        public final Double accuracy;
        public final Long time;

        LocationOverrides(Boolean enabled, String provider, Double latitude,
                          Double longitude, Double altitude, Double accuracy, Long time) {
            this.enabled = enabled;
            this.provider = provider;
            this.latitude = latitude;
            this.longitude = longitude;
            this.altitude = altitude;
            this.accuracy = accuracy;
            this.time = time;
        }

        public boolean isEmpty() {
            return enabled == null && provider.isEmpty() && latitude == null
                    && longitude == null && altitude == null
                    && accuracy == null && time == null;
        }
    }

    public static LocationOverrides getLocationOverrides(Context context) {
        SharedPreferences p = prefs(context);
        Boolean enabled = null;
        String rawEnabled = p.getString(KEY_LOCATION_ENABLED, "");
        if ("1".equals(rawEnabled)) enabled = Boolean.TRUE;
        else if ("0".equals(rawEnabled)) enabled = Boolean.FALSE;
        String provider = p.getString(KEY_LOCATION_PROVIDER, "");
        if (provider == null) provider = "";
        return new LocationOverrides(enabled, provider,
                parseDouble(p.getString(KEY_LOCATION_LATITUDE, "")),
                parseDouble(p.getString(KEY_LOCATION_LONGITUDE, "")),
                parseDouble(p.getString(KEY_LOCATION_ALTITUDE, "")),
                parseDouble(p.getString(KEY_LOCATION_ACCURACY, "")),
                parseLong(p.getString(KEY_LOCATION_TIME, "")));
    }

    public static void setLocationOverrides(Context context, boolean enabled, String provider,
                                            double latitude, double longitude, double altitude,
                                            double accuracy, long time) {
        prefs(context).edit()
                .putString(KEY_LOCATION_ENABLED, enabled ? "1" : "0")
                .putString(KEY_LOCATION_PROVIDER, provider)
                .putString(KEY_LOCATION_LATITUDE, Double.toString(latitude))
                .putString(KEY_LOCATION_LONGITUDE, Double.toString(longitude))
                .putString(KEY_LOCATION_ALTITUDE, Double.toString(altitude))
                .putString(KEY_LOCATION_ACCURACY, Double.toString(accuracy))
                .putString(KEY_LOCATION_TIME, Long.toString(time))
                .apply();
    }

    public static void clearLocationOverrides(Context context) {
        prefs(context).edit()
                .remove(KEY_LOCATION_ENABLED)
                .remove(KEY_LOCATION_PROVIDER)
                .remove(KEY_LOCATION_LATITUDE)
                .remove(KEY_LOCATION_LONGITUDE)
                .remove(KEY_LOCATION_ALTITUDE)
                .remove(KEY_LOCATION_ACCURACY)
                .remove(KEY_LOCATION_TIME)
                .apply();
    }

    private static Double parseDouble(String raw) {
        if (raw == null || raw.isEmpty()) return null;
        try {
            return Double.parseDouble(raw);
        } catch (NumberFormatException ignored) {
            return null;
        }
    }

    private static Long parseLong(String raw) {
        if (raw == null || raw.isEmpty()) return null;
        try {
            return Long.parseLong(raw);
        } catch (NumberFormatException ignored) {
            return null;
        }
    }

    /**
     * 校验并规范化 MAC：支持冒号/短横线分隔或 12 位连续十六进制。
     * 空输入返回 ""（恢复默认）；格式非法返回 null。
     */
    public static String normalizeMac(String input) {
        if (input == null) return "";
        String raw = input.trim();
        if (raw.isEmpty()) return "";
        String s = raw.replace('-', ':').toUpperCase(Locale.ROOT);
        if (s.indexOf(':') < 0 && s.length() == 12 && s.matches("[0-9A-F]{12}")) {
            s = s.substring(0, 2) + ":" + s.substring(2, 4) + ":" + s.substring(4, 6)
                    + ":" + s.substring(6, 8) + ":" + s.substring(8, 10)
                    + ":" + s.substring(10, 12);
        }
        String[] parts = s.split(":", -1);
        if (parts.length != 6) return null;
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < 6; i++) {
            String part = parts[i];
            if (part.isEmpty() || part.length() > 2) return null;
            for (int j = 0; j < part.length(); j++) {
                if (Character.digit(part.charAt(j), 16) < 0) return null;
            }
            if (part.length() == 1) part = "0" + part;
            if (i > 0) out.append(':');
            out.append(part);
        }
        return out.toString();
    }

    /** 虚拟环境当前语言：已设置则用设置值，否则沿用宿主系统语言。 */
    public static Locale currentLocale(Context context) {
        String tag = getLocaleTag(context);
        if (tag.isEmpty()) return Locale.getDefault();
        Locale locale = Locale.forLanguageTag(tag);
        return locale.getLanguage().isEmpty() ? Locale.getDefault() : locale;
    }

    public static String labelForTag(String tag) {
        for (String[] item : LANGUAGES) {
            if (item[0].equals(tag)) return item[1];
        }
        return tag;
    }
}
