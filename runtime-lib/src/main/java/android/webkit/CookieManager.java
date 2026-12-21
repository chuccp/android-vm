package android.webkit;

import java.util.HashMap;
import java.util.Map;

/** Process-local WebKit cookie jar facade (standard Android API). */
public class CookieManager {
    private static CookieManager sInstance;
    private final Map<String, Map<String, String>> mCookies = new HashMap<>();
    private boolean mAcceptCookie = true;

    private CookieManager() {}

    public static CookieManager getInstance() {
        synchronized (CookieManager.class) {
            if (sInstance == null) sInstance = new CookieManager();
            return sInstance;
        }
    }

    public void setAcceptCookie(boolean accept) { mAcceptCookie = accept; }
    public boolean acceptCookie() { return mAcceptCookie; }
    public void setAcceptThirdPartyCookies(WebView webview, boolean accept) {}
    public boolean acceptThirdPartyCookies(WebView webview) { return mAcceptCookie; }

    public void setCookie(String url, String value) {
        if (url == null || value == null || !mAcceptCookie) return;
        String host = hostOf(url);
        Map<String, String> jar = mCookies.get(host);
        if (jar == null) { jar = new HashMap<>(); mCookies.put(host, jar); }
        int semi = value.indexOf(';');
        String pair = semi >= 0 ? value.substring(0, semi) : value;
        int eq = pair.indexOf('=');
        if (eq > 0) jar.put(pair.substring(0, eq).trim(), pair.substring(eq + 1).trim());
    }

    public void setCookie(String url, String value, ValueCallback<Boolean> callback) {
        setCookie(url, value);
        if (callback != null) callback.onReceiveValue(Boolean.TRUE);
    }

    public String getCookie(String url) {
        if (url == null) return null;
        Map<String, String> jar = mCookies.get(hostOf(url));
        if (jar == null || jar.isEmpty()) return null;
        StringBuilder sb = new StringBuilder();
        for (Map.Entry<String, String> e : jar.entrySet()) {
            if (sb.length() > 0) sb.append("; ");
            sb.append(e.getKey()).append('=').append(e.getValue());
        }
        return sb.toString();
    }

    public boolean hasCookies() { return !mCookies.isEmpty(); }
    public boolean hasCookies(String url) { return getCookie(url) != null; }
    public void removeAllCookies(ValueCallback<Boolean> callback) {
        mCookies.clear();
        if (callback != null) callback.onReceiveValue(Boolean.TRUE);
    }
    public void removeSessionCookies(ValueCallback<Boolean> callback) {
        removeAllCookies(callback);
    }
    public void removeAllCookies() { mCookies.clear(); }
    public void removeSessionCookies() { mCookies.clear(); }
    public void removeSessionCookie() { mCookies.clear(); }
    public void removeAllCookie() { mCookies.clear(); }
    /** AOSP hidden/SystemApi: drop cookies whose expiry has passed (jar keeps no expired entries). */
    public void removeExpiredCookie() {}
    public void flush() {}

    private static boolean sAcceptFileSchemeCookies = false;
    public static boolean allowFileSchemeCookies() { return sAcceptFileSchemeCookies; }
    public static void setAcceptFileSchemeCookies(boolean accept) { sAcceptFileSchemeCookies = accept; }

    private static String hostOf(String url) {
        int scheme = url.indexOf("://");
        int start = scheme >= 0 ? scheme + 3 : 0;
        int slash = url.indexOf('/', start);
        return slash >= 0 ? url.substring(start, slash) : url.substring(start);
    }
}
