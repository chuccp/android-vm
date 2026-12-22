package com.dexvm.host.settings;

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

    private static final String PREFS_NAME = "dexvm_settings";
    private static final String KEY_LOCALE = "vm_locale";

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
