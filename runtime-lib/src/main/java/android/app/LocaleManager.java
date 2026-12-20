package android.app;

import android.os.LocaleList;

/**
 * AOSP android.app.LocaleManager（API 33+）公开面投影。
 * 系统 Locale 与进程默认一致；应用级覆盖保持空列表（未调用 setApplicationLocales）。
 */
public final class LocaleManager {
    private LocaleList mApplicationLocales = LocaleList.getEmptyLocaleList();

    public LocaleManager() {
    }

    public LocaleList getSystemLocales() {
        return LocaleList.getDefault();
    }

    public LocaleList getApplicationLocales() {
        return mApplicationLocales;
    }

    public LocaleList getApplicationLocales(String packageName) {
        return LocaleList.getEmptyLocaleList();
    }

    public void setApplicationLocales(LocaleList locales) {
        mApplicationLocales = locales == null ? LocaleList.getEmptyLocaleList() : locales;
    }
}