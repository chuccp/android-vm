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

    public static void setDataDirectorySuffix(String suffix) {
        sDataDirectorySuffix = suffix;
    }

    public static String getDataDirectorySuffix() {
        return sDataDirectorySuffix;
    }

    private String mUrl;

    public void loadUrl(String url) {
        mUrl = url;
    }

    public void loadData(String data, String mimeType, String encoding) {
        mUrl = data;
    }

    public void loadDataWithBaseURL(String baseUrl, String data, String mimeType,
                                    String encoding, String historyUrl) {
        mUrl = data;
    }

    public String getUrl() {
        return mUrl;
    }

    private WebViewClient mWebViewClient;
    private WebChromeClient mWebChromeClient;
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

    public void reload() {
    }

    public void stopLoading() {
    }

    public void clearCache(boolean includeDiskFiles) {
    }

    public void destroy() {
    }
}
