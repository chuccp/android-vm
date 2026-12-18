package android.webkit;

/**
 * Guest 侧 android.webkit.WebBackForwardList（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WebBackForwardList implements java.lang.Cloneable {

    public WebBackForwardList() {
    }

    public android.webkit.WebHistoryItem getCurrentItem() {
        return null;
    }

    public int getCurrentIndex() {
        return 0;
    }

    public android.webkit.WebHistoryItem getItemAtIndex(int a0) {
        return null;
    }

    public int getSize() {
        return 0;
    }

    public android.webkit.WebBackForwardList clone() {
        return null;
    }
}
