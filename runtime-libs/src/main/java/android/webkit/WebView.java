package android.webkit;

import android.content.Context;
import android.util.AttributeSet;
import android.widget.AbsoluteLayout;

/** Offline WebView surface; HTML bytes are mirrored to a real host WebView. */
public class WebView extends AbsoluteLayout {
    private CharSequence mText = "";
    private String mUrl = "about:blank";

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
        mText = data == null ? "" : data;
    }

    public void loadDataWithBaseURL(String baseUrl, String data, String mimeType,
                                    String encoding, String historyUrl) {
        mText = data == null ? "" : data;
    }

    public void loadUrl(String url) {
        mUrl = url == null ? "about:blank" : url;
    }

    public String getUrl() {
        return mUrl;
    }

    public void reload() {
    }

    public void stopLoading() {
    }
}
