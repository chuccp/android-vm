package android.webkit;

/** Guest 侧 android.webkit.WebViewClient（lib owner，最小面）。 */
public class WebViewClient {

    public boolean shouldOverrideUrlLoading(WebView view, String url) {
        return false;
    }

    public void onPageStarted(WebView view, String url, Object favicon) {
    }

    public void onPageFinished(WebView view, String url) {
    }

    public void onLoadResource(WebView view, String url) {
    }

    @Deprecated
    public void onReceivedError(WebView view, int errorCode, String description,
                                String failingUrl) {
    }

    public void onPageCommitVisible(WebView view, String url) {
    }

    public void doUpdateVisitedHistory(WebView view, String url, boolean isReload) {
    }
}
