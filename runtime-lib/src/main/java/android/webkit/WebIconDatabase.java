package android.webkit;

/**
 * Guest 侧 android.webkit.WebIconDatabase（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WebIconDatabase {

    public WebIconDatabase() {
    }

    public void open(java.lang.String a0) {
    }

    public void close() {
    }

    public void removeAllIcons() {
    }

    public void requestIconForPageUrl(java.lang.String a0, android.webkit.WebIconDatabase.IconListener a1) {
    }

    public void retainIconForPageUrl(java.lang.String a0) {
    }

    public void releaseIconForPageUrl(java.lang.String a0) {
    }

    public static android.webkit.WebIconDatabase getInstance() {
        return null;
    }

    public interface IconListener {

        default void onReceivedIcon(java.lang.String a0, android.graphics.Bitmap a1) {
        }
    }
}
