package android.webkit;

import android.content.Context;
import android.util.AttributeSet;
import android.widget.FrameLayout;

/**
 * Guest 侧 android.webkit.WebView（lib owner）。
 *
 * <p>真实 WebView 由宿主侧能力承接；这里只提供与直装一致的视图树节点
 * （布局/测量复用 FrameLayout），让真实布局能完整 inflate 出来。
 */
public class WebView extends FrameLayout {

    public WebView(Context context) {
        super(context);
    }

    public WebView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public WebView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public WebView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private static String sDataDirectorySuffix;
    private static android.content.pm.PackageInfo sCurrentPackageInfo;

    public static void setWebContentsDebuggingEnabled(boolean enabled) {
        // VM 环境无内核 WebView 调试管道：保持 Android 静态 API 语义为 no-op。
    }

    public static android.content.pm.PackageInfo getCurrentWebViewPackage() {
        if (sCurrentPackageInfo != null) return sCurrentPackageInfo;
        try {
            String packageName = "com.google.android.webview";
            android.content.Context context =
                    android.app.ActivityThread.currentApplication();
            if (context != null) {
                sCurrentPackageInfo = context.getPackageManager()
                        .getPackageInfo(packageName, 0);
            }
        } catch (Throwable ignored) {
        }
        return sCurrentPackageInfo;
    }

    public static void setDataDirectorySuffix(String suffix) {
        if (suffix == null) {
            throw new NullPointerException("suffix cannot be null");
        }
        if (suffix.indexOf('/') != -1) {
            throw new IllegalArgumentException("Suffix cannot contain '/'");
        }
        synchronized (WebView.class) {
            if (sDataDirectorySuffix != null) {
                throw new IllegalStateException("Data directory suffix already set");
            }
            sDataDirectorySuffix = suffix;
        }
    }

    public static String getDataDirectorySuffix() {
        return sDataDirectorySuffix;
    }

    private String mUrl;
    private boolean mDestroyed;

    private void checkNotDestroyed() {
        if (mDestroyed) {
            throw new IllegalStateException("WebView has been destroyed");
        }
    }

    public void loadUrl(String url) {
        checkNotDestroyed();
        mUrl = url;
    }

    public void loadData(String data, String mimeType, String encoding) {
        checkNotDestroyed();
        mUrl = data;
    }

    public void loadDataWithBaseURL(String baseUrl, String data, String mimeType,
                                    String encoding, String historyUrl) {
        checkNotDestroyed();
        mUrl = data;
    }

    public String getUrl() {
        return mUrl;
    }

    public String getOriginalUrl() {
        return mUrl;
    }

    public void postUrl(String url, byte[] postData) {
        checkNotDestroyed();
        mUrl = url;
    }

    /** AOSP WebView.evaluateJavascript：无内核 JS 引擎时回传 JSON "null"，保证回调契约不断。 */
    public void evaluateJavascript(String script, ValueCallback<String> resultCallback) {
        checkNotDestroyed();
        if (resultCallback != null) resultCallback.onReceiveValue("null");
    }

    public void addJavascriptInterface(Object object, String name) {
        checkNotDestroyed();
    }

    public void removeJavascriptInterface(String name) {
        checkNotDestroyed();
    }

    public String getTitle() {
        return null;
    }

    public int getProgress() {
        return 100;
    }

    public android.graphics.Bitmap getFavicon() {
        return null;
    }

    public int getContentHeight() {
        return getHeight();
    }

    public boolean canGoBack() { return false; }
    public void goBack() { checkNotDestroyed(); }
    public boolean canGoForward() { return false; }
    public void goForward() { checkNotDestroyed(); }
    public boolean canGoBackOrForward(int steps) { return false; }
    public void goBackOrForward(int steps) { checkNotDestroyed(); }
    public void clearHistory() { checkNotDestroyed(); }
    public void clearFormData() {}
    public boolean canZoomIn() { return false; }
    public boolean canZoomOut() { return false; }
    public boolean zoomIn() { return false; }
    public boolean zoomOut() { return false; }
    public float getScale() { return 1f; }
    public void setInitialScale(int scaleInPercent) {}
    public boolean pageUp(boolean top) { return false; }
    public boolean pageDown(boolean bottom) { return false; }
    public void setPictureListener(PictureListener listener) {}

    private WebViewClient mWebViewClient;
    private WebChromeClient mWebChromeClient;
    private DownloadListener mDownloadListener;
    private final WebSettings mSettings = new WebSettings();

    public void setWebViewClient(WebViewClient client) {
        mWebViewClient = client;
    }

    public WebViewClient getWebViewClient() {
        return mWebViewClient;
    }

    public void setWebChromeClient(WebChromeClient client) {
        mWebChromeClient = client;
    }

    public WebChromeClient getWebChromeClient() {
        return mWebChromeClient;
    }

    public WebSettings getSettings() {
        return mSettings;
    }

    public void setDownloadListener(DownloadListener listener) {
        mDownloadListener = listener;
    }

    public DownloadListener getDownloadListener() {
        return mDownloadListener;
    }

    public void reload() {
        checkNotDestroyed();
    }

    public void stopLoading() {
        checkNotDestroyed();
    }

    public void clearCache(boolean includeDiskFiles) {
    }

    public void destroy() {
        mDestroyed = true;
    }

    public interface FindListener {


        default void onFindResultReceived(int a0, int a1, boolean a2) {
        }
    }

    public class HitTestResult {

        public static final int ANCHOR_TYPE = 1;
        public static final int EDIT_TEXT_TYPE = 9;
        public static final int EMAIL_TYPE = 4;
        public static final int GEO_TYPE = 3;
        public static final int IMAGE_ANCHOR_TYPE = 6;
        public static final int IMAGE_TYPE = 5;
        public static final int PHONE_TYPE = 2;
        public static final int SRC_ANCHOR_TYPE = 7;
        public static final int SRC_IMAGE_ANCHOR_TYPE = 8;
        public static final int UNKNOWN_TYPE = 0;

        public HitTestResult() {
        }

        public int getType() {
            return 0;
        }

        public java.lang.String getExtra() {
            return null;
        }
    }

    public interface PictureListener {


        default void onNewPicture(android.webkit.WebView a0, android.graphics.Picture a1) {
        }
    }

    public class WebViewTransport {


        public WebViewTransport(android.webkit.WebView a0) {
        }

        public void setWebView(android.webkit.WebView a0) {
        }

        public android.webkit.WebView getWebView() {
            return null;
        }
    }
}
