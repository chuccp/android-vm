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

    static {
        VALUES.put("android_id", "2bc3d8b13db5ba13");
        VALUES.put("screen_brightness_mode", "0");
        VALUES.put("user_setup_complete", "1");
        VALUES.put("device_provisioned", "1");
        VALUES.put("development_settings_enabled", "0");
    }

    private static synchronized String rawGet(String name) {
        return name == null ? null : VALUES.get(name);
    }

    private static synchronized void rawPut(String name, String value) {
        if (name == null) return;
        if (value == null) VALUES.remove(name);
        else VALUES.put(name, value);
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
            return rawGet(name);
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

        public static float getFloat(ContentResolver resolver, String name, float def) {
            return parseFloat(rawGet(name), def);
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

        public static float getFloat(ContentResolver resolver, String name, float def) {
            return parseFloat(rawGet(name), def);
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
