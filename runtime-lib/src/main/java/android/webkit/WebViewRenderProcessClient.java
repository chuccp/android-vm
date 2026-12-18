package android.webkit;

/**
 * Guest 侧 android.webkit.WebViewRenderProcessClient（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WebViewRenderProcessClient {

    public WebViewRenderProcessClient() {
    }

    public void onRenderProcessUnresponsive(android.webkit.WebView a0, android.webkit.WebViewRenderProcess a1) {
    }

    public void onRenderProcessResponsive(android.webkit.WebView a0, android.webkit.WebViewRenderProcess a1) {
    }
}
