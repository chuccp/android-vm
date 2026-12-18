package android.webkit;

/**
 * Guest 侧 android.webkit.WebViewDatabase（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WebViewDatabase {

    public WebViewDatabase() {
    }

    public static android.webkit.WebViewDatabase getInstance(android.content.Context a0) {
        return null;
    }

    public boolean hasUsernamePassword() {
        return false;
    }

    public void clearUsernamePassword() {
    }

    public boolean hasHttpAuthUsernamePassword() {
        return false;
    }

    public void clearHttpAuthUsernamePassword() {
    }

    public void setHttpAuthUsernamePassword(java.lang.String a0, java.lang.String a1, java.lang.String a2, java.lang.String a3) {
    }

    public java.lang.String[] getHttpAuthUsernamePassword(java.lang.String a0, java.lang.String a1) {
        return null;
    }

    public boolean hasFormData() {
        return false;
    }

    public void clearFormData() {
    }
}
