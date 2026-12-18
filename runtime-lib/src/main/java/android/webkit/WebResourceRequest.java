package android.webkit;

/**
 * Guest 侧 android.webkit.WebResourceRequest（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface WebResourceRequest {

    default android.net.Uri getUrl() {
        return null;
    }

    default boolean isForMainFrame() {
        return false;
    }

    default boolean isRedirect() {
        return false;
    }

    default boolean hasGesture() {
        return false;
    }

    default java.lang.String getMethod() {
        return null;
    }

    default java.util.Map getRequestHeaders() {
        return null;
    }
}
