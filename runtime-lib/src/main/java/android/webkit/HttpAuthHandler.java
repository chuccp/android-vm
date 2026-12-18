package android.webkit;

/**
 * Guest 侧 android.webkit.HttpAuthHandler（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class HttpAuthHandler extends android.os.Handler {

    public HttpAuthHandler() {
    }

    public boolean useHttpAuthUsernamePassword() {
        return false;
    }

    public void cancel() {
    }

    public void proceed(java.lang.String a0, java.lang.String a1) {
    }
}
