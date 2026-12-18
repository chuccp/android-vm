package android.webkit;

import android.content.Context;

/** Deprecated WebView cookie sync manager; guest has no WebView cookie store. */
public class CookieSyncManager {
    private static CookieSyncManager sRef;

    private CookieSyncManager() {}

    public static CookieSyncManager createInstance(Context context) {
        synchronized (CookieSyncManager.class) {
            if (sRef == null) sRef = new CookieSyncManager();
            return sRef;
        }
    }

    public static CookieSyncManager getInstance() {
        synchronized (CookieSyncManager.class) {
            if (sRef == null) sRef = new CookieSyncManager();
            return sRef;
        }
    }

    public void startSync() {}
    public void stopSync() {}
    public void sync() {}
    public void resetSync() {}
    public void syncNow() {}
    public static void setInterval(long interval) {}
    public static long getInterval() { return 0; }
}
