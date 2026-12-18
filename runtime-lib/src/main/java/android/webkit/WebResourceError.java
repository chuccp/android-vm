package android.webkit;

/**
 * Guest 侧 android.webkit.WebResourceError（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WebResourceError {

    public WebResourceError() {
    }

    public int getErrorCode() {
        return 0;
    }

    public java.lang.CharSequence getDescription() {
        return null;
    }
}
