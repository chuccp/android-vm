package android.provider;

import android.content.ContentResolver;

public final class Settings {
    private Settings() {
    }

    public static final class Secure {
        public static final String ANDROID_ID = "android_id";

        private Secure() {
        }

        public static String getString(ContentResolver resolver, String name) {
            if (ANDROID_ID.equals(name)) return "2bc3d8b13db5ba13";
            return null;
        }
    }

    public static final class System {
        public static final String SCREEN_BRIGHTNESS_MODE =
                "screen_brightness_mode";

        private System() {
        }

        public static String getString(ContentResolver resolver, String name) {
            if (SCREEN_BRIGHTNESS_MODE.equals(name)) return "0";
            return null;
        }
    }

    public static final class Global {
        public static final String DEVELOPMENT_SETTINGS_ENABLED =
                "development_settings_enabled";

        private Global() {
        }

        public static String getString(ContentResolver resolver, String name) {
            return null;
        }
    }
}
