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
}
