package android.provider;

import android.content.ContentResolver;
import android.content.Context;
import android.content.res.Configuration;
import android.net.Uri;

import java.util.HashMap;
import java.util.Map;

/** Generic Android Settings provider surface (VM-scoped in-memory values). */
public final class Settings {
    private Settings() {
    }

    private static final Map<String, String> VALUES = new HashMap<String, String>();

    private static final String ANDROID_ID_PREFS_NAME = "__vm_secure_settings";
    private static final String ANDROID_ID_KEY_PREFIX = "android_id:";

    static {
        VALUES.put("screen_brightness_mode", "0");
        VALUES.put("user_setup_complete", "1");
        VALUES.put("device_provisioned", "1");
        VALUES.put("development_settings_enabled", "1");
        VALUES.put("adb_enabled", "1");
        VALUES.put("adb_wifi_enabled", "0");
    }

    private static synchronized String rawGet(String name) {
        return name == null ? null : VALUES.get(name);
    }

    private static synchronized void rawPut(String name, String value) {
        if (name == null) return;
        if (value == null) VALUES.remove(name);
        else VALUES.put(name, value);
    }

    /** ANDROID_ID 作用域键：guest 应用包名 + 用户（VM 单用户，隐式 user 0）。 */
    private static String androidIdScopeKey() {
        String pkg = android.content.VmIdentity.packageName();
        if (pkg == null || pkg.isEmpty()) {
            pkg = android.app.ActivityThread.currentPackageName();
        }
        if (pkg == null) pkg = "";
        return ANDROID_ID_KEY_PREFIX + pkg;
    }

    private static boolean isValidAndroidId(String value) {
        if (value == null || value.length() != 16) return false;
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        }
        return true;
    }

    /** 64 位密码学随机值，格式化为 16 位小写十六进制。 */
    private static String generateAndroidId() {
        byte[] bytes = new byte[8];
        new java.security.SecureRandom().nextBytes(bytes);
        final String digits = "0123456789abcdef";
        char[] hex = new char[16];
        for (int i = 0; i < 8; i++) {
            int b = bytes[i] & 0xff;
            hex[i * 2] = digits.charAt(b >>> 4);
            hex[i * 2 + 1] = digits.charAt(b & 0x0f);
        }
        return new String(hex);
    }

    /**
     * Settings.Secure.ANDROID_ID：首次取用生成并持久化，之后同一 guest 应用
     * 稳定返回同一值；不同 guest 包名作用域不同 => 不同值（经 VmPrefsStore
     * 落到当前 guest 数据根，跨启动稳定）。
     */
    private static synchronized String getOrCreateAndroidId() {
        String key = androidIdScopeKey();
        android.content.SharedPreferences prefs =
                android.content.SharedPreferencesImpl.getInstance(ANDROID_ID_PREFS_NAME);
        String existing = prefs.getString(key, null);
        if (isValidAndroidId(existing)) return existing;
        String generated = generateAndroidId();
        prefs.edit().putString(key, generated).commit();
        return generated;
    }

    private static int parseInt(String value, int def) {
        if (value == null) return def;
        try {
            return Integer.parseInt(value);
        } catch (NumberFormatException e) {
            return def;
        }
    }

    private static long parseLong(String value, long def) {
        if (value == null) return def;
        try {
            return Long.parseLong(value);
        } catch (NumberFormatException e) {
            return def;
        }
    }

    private static float parseFloat(String value, float def) {
        if (value == null) return def;
        try {
            return Float.parseFloat(value);
        } catch (NumberFormatException e) {
            return def;
        }
    }

    public static boolean canDrawOverlays(Context context) {
        return false;
    }

    public static final class SettingNotFoundException extends Exception {
        public SettingNotFoundException() {
            super();
        }

        public SettingNotFoundException(String message) {
            super(message);
        }
    }

    public static final class Secure {
        public static final String ANDROID_ID = "android_id";
        public static final String USER_SETUP_COMPLETE = "user_setup_complete";
        public static final String DEVICE_PROVISIONED = "device_provisioned";
        public static final String ADB_ENABLED = "adb_enabled";
        public static final String ACCESSIBILITY_ENABLED = "accessibility_enabled";
        public static final String ENABLED_ACCESSIBILITY_SERVICES = "enabled_accessibility_services";
        public static final String INSTALL_NON_MARKET_APPS = "install_non_market_apps";

        private Secure() {
        }

        public static String getString(ContentResolver resolver, String name) {
            if (ANDROID_ID.equals(name)) {
                String stored = rawGet(name);
                if (stored != null) return stored;
                return getOrCreateAndroidId();
            }
            return rawGet(name);
        }

        public static String getStringForUser(ContentResolver resolver, String name, int userHandle) {
            return getString(resolver, name);
        }

        public static int getIntForUser(ContentResolver resolver, String name, int def, int userHandle) {
            return getInt(resolver, name, def);
        }

        public static boolean putStringForUser(ContentResolver resolver, String name, String value, int userHandle) {
            rawPut(name, value);
            return true;
        }

        public static int getInt(ContentResolver resolver, String name, int def) {
            return parseInt(rawGet(name), def);
        }

        public static int getInt(ContentResolver resolver, String name)
                throws SettingNotFoundException {
            String v = ANDROID_ID.equals(name)
                    ? getString(resolver, name) : rawGet(name);
            if (v == null) throw new SettingNotFoundException(name);
            try {
                return Integer.parseInt(v);
            } catch (NumberFormatException e) {
                throw new SettingNotFoundException(name);
            }
        }

        public static long getLong(ContentResolver resolver, String name, long def) {
            return parseLong(rawGet(name), def);
        }

        public static long getLong(ContentResolver resolver, String name)
                throws SettingNotFoundException {
            String v = rawGet(name);
            if (v == null) throw new SettingNotFoundException(name);
            try {
                return Long.parseLong(v);
            } catch (NumberFormatException e) {
                throw new SettingNotFoundException(name);
            }
        }

        public static float getFloat(ContentResolver resolver, String name, float def) {
            return parseFloat(rawGet(name), def);
        }

        public static float getFloat(ContentResolver resolver, String name)
                throws SettingNotFoundException {
            String v = rawGet(name);
            if (v == null) throw new SettingNotFoundException(name);
            try {
                return Float.parseFloat(v);
            } catch (NumberFormatException e) {
                throw new SettingNotFoundException(name);
            }
        }

        public static boolean putString(ContentResolver resolver, String name, String value) {
            rawPut(name, value);
            return true;
        }

        public static boolean putInt(ContentResolver resolver, String name, int value) {
            rawPut(name, Integer.toString(value));
            return true;
        }

        public static boolean putLong(ContentResolver resolver, String name, long value) {
            rawPut(name, Long.toString(value));
            return true;
        }

        public static boolean putFloat(ContentResolver resolver, String name, float value) {
            rawPut(name, Float.toString(value));
            return true;
        }

        public static Uri getUriFor(String name) {
            return Uri.parse("content://settings/secure/" + name);
        }
    }

    public static final class System {
        public static final String SCREEN_BRIGHTNESS_MODE = "screen_brightness_mode";
        public static final String SCREEN_BRIGHTNESS = "screen_brightness";
        public static final String SCREEN_OFF_TIMEOUT = "screen_off_timeout";
        public static final String FONT_SCALE = "font_scale";
        public static final String ACCELEROMETER_ROTATION = "accelerometer_rotation";
        public static final String DEFAULT_NOTIFICATION_URI = "content://settings/system/notification_sound";

        private System() {
        }

        public static String getString(ContentResolver resolver, String name) {
            return rawGet(name);
        }

        public static String getStringForUser(ContentResolver resolver, String name, int userHandle) {
            return getString(resolver, name);
        }

        public static int getIntForUser(ContentResolver resolver, String name, int def, int userHandle) {
            return getInt(resolver, name, def);
        }

        public static int getInt(ContentResolver resolver, String name, int def) {
            return parseInt(rawGet(name), def);
        }

        public static int getInt(ContentResolver resolver, String name)
                throws SettingNotFoundException {
            String v = rawGet(name);
            if (v == null) throw new SettingNotFoundException(name);
            try {
                return Integer.parseInt(v);
            } catch (NumberFormatException e) {
                throw new SettingNotFoundException(name);
            }
        }

        public static long getLong(ContentResolver resolver, String name, long def) {
            return parseLong(rawGet(name), def);
        }

        public static long getLong(ContentResolver resolver, String name)
                throws SettingNotFoundException {
            String v = rawGet(name);
            if (v == null) throw new SettingNotFoundException(name);
            try {
                return Long.parseLong(v);
            } catch (NumberFormatException e) {
                throw new SettingNotFoundException(name);
            }
        }

        public static float getFloat(ContentResolver resolver, String name, float def) {
            return parseFloat(rawGet(name), def);
        }

        public static float getFloat(ContentResolver resolver, String name)
                throws SettingNotFoundException {
            String v = rawGet(name);
            if (v == null) throw new SettingNotFoundException(name);
            try {
                return Float.parseFloat(v);
            } catch (NumberFormatException e) {
                throw new SettingNotFoundException(name);
            }
        }

        public static boolean putString(ContentResolver resolver, String name, String value) {
            rawPut(name, value);
            return true;
        }

        public static boolean putInt(ContentResolver resolver, String name, int value) {
            rawPut(name, Integer.toString(value));
            return true;
        }

        public static boolean putLong(ContentResolver resolver, String name, long value) {
            rawPut(name, Long.toString(value));
            return true;
        }

        public static boolean putFloat(ContentResolver resolver, String name, float value) {
            rawPut(name, Float.toString(value));
            return true;
        }

        public static Uri getUriFor(String name) {
            return Uri.parse("content://settings/system/" + name);
        }

        public static boolean canWrite(Context context) {
            return true;
        }

        public static void getConfiguration(ContentResolver resolver, Configuration outConfig) {
        }
    }

    public static final class Global {
        public static final String DEVELOPMENT_SETTINGS_ENABLED = "development_settings_enabled";
        public static final String ADB_ENABLED = "adb_enabled";
        public static final String AUTO_TIME = "auto_time";
        public static final String AUTO_TIME_ZONE = "auto_time_zone";
        public static final String STAY_ON_WHILE_PLUGGED_IN = "stay_on_while_plugged_in";

        private Global() {
        }

        public static String getString(ContentResolver resolver, String name) {
            return rawGet(name);
        }

        public static String getStringForUser(ContentResolver resolver, String name, int userHandle) {
            return getString(resolver, name);
        }

        public static int getIntForUser(ContentResolver resolver, String name, int def, int userHandle) {
            return getInt(resolver, name, def);
        }

        public static int getInt(ContentResolver resolver, String name, int def) {
            return parseInt(rawGet(name), def);
        }

        public static int getInt(ContentResolver resolver, String name)
                throws SettingNotFoundException {
            String v = rawGet(name);
            if (v == null) throw new SettingNotFoundException(name);
            try {
                return Integer.parseInt(v);
            } catch (NumberFormatException e) {
                throw new SettingNotFoundException(name);
            }
        }

        public static long getLong(ContentResolver resolver, String name, long def) {
            return parseLong(rawGet(name), def);
        }

        public static long getLong(ContentResolver resolver, String name)
                throws SettingNotFoundException {
            String v = rawGet(name);
            if (v == null) throw new SettingNotFoundException(name);
            try {
                return Long.parseLong(v);
            } catch (NumberFormatException e) {
                throw new SettingNotFoundException(name);
            }
        }

        public static float getFloat(ContentResolver resolver, String name, float def) {
            return parseFloat(rawGet(name), def);
        }

        public static float getFloat(ContentResolver resolver, String name)
                throws SettingNotFoundException {
            String v = rawGet(name);
            if (v == null) throw new SettingNotFoundException(name);
            try {
                return Float.parseFloat(v);
            } catch (NumberFormatException e) {
                throw new SettingNotFoundException(name);
            }
        }

        public static boolean putString(ContentResolver resolver, String name, String value) {
            rawPut(name, value);
            return true;
        }

        public static boolean putInt(ContentResolver resolver, String name, int value) {
            rawPut(name, Integer.toString(value));
            return true;
        }

        public static boolean putLong(ContentResolver resolver, String name, long value) {
            rawPut(name, Long.toString(value));
            return true;
        }

        public static boolean putFloat(ContentResolver resolver, String name, float value) {
            rawPut(name, Float.toString(value));
            return true;
        }

        public static Uri getUriFor(String name) {
            return Uri.parse("content://settings/global/" + name);
        }
    }
}
