package android.webkit;

import android.content.Context;
import android.util.AttributeSet;
import android.widget.AbsoluteLayout;

/** Offline WebView surface; HTML bytes are mirrored to a real host WebView. */
public class WebView extends AbsoluteLayout {
    private static String sDataDirectorySuffix;
    private static android.content.pm.PackageInfo sCurrentPackageInfo;
    private CharSequence mText = "";
    private String mUrl = "about:blank";
    private boolean mDestroyed;

    public WebView(Context context) {
        super(context);
    }

    public WebView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public WebView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public void loadData(String data, String mimeType, String encoding) {
        ensureLive();
        mText = data == null ? "" : data;
    }

    public void loadDataWithBaseURL(String baseUrl, String data, String mimeType,
                                    String encoding, String historyUrl) {
        ensureLive();
        mText = data == null ? "" : data;
    }

    public void loadUrl(String url) {
        ensureLive();
        mUrl = url == null ? "about:blank" : url;
    }

    public String getUrl() {
        return mUrl;
    }

    public static void setDataDirectorySuffix(String suffix) {
        if (suffix == null) throw new NullPointerException("suffix == null");
        if (sDataDirectorySuffix != null) {
            throw new IllegalStateException("WebView data directory suffix already set");
        }
        sDataDirectorySuffix = suffix;
    }

    public static android.content.pm.PackageInfo getCurrentWebViewPackage() {
        return sCurrentPackageInfo;
    }

    public void destroy() {
        if (mDestroyed) return;
        mDestroyed = true;
        mText = "";
    }

    public void reload() {
    }

    public void stopLoading() {
    }

    private void ensureLive() {
        if (mDestroyed) throw new IllegalStateException("WebView has been destroyed");
    }
}
