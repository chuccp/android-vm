package android.text;

/**
 * Guest 侧 android.text.ClipboardManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ClipboardManager {

    public ClipboardManager() {
    }

    public java.lang.CharSequence getText() {
        return null;
    }

    public void setText(java.lang.CharSequence a0) {
    }

    public boolean hasText() {
        return false;
    }
}
