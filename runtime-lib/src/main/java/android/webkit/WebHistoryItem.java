package android.webkit;

/**
 * Guest 侧 android.webkit.WebHistoryItem（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WebHistoryItem implements java.lang.Cloneable {

    public WebHistoryItem() {
    }

    public java.lang.String getUrl() {
        return null;
    }

    public java.lang.String getOriginalUrl() {
        return null;
    }

    public java.lang.String getTitle() {
        return null;
    }

    public android.graphics.Bitmap getFavicon() {
        return null;
    }

    public android.webkit.WebHistoryItem clone() {
        return null;
    }
}
