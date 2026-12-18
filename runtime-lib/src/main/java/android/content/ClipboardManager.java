package android.content;

/**
 * Guest 侧 android.content.ClipboardManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ClipboardManager extends android.text.ClipboardManager {

    public ClipboardManager() {
    }

    public void setPrimaryClip(android.content.ClipData a0) {
    }

    public void clearPrimaryClip() {
    }

    public android.content.ClipData getPrimaryClip() {
        return null;
    }

    public android.content.ClipDescription getPrimaryClipDescription() {
        return null;
    }

    public boolean hasPrimaryClip() {
        return false;
    }

    public void addPrimaryClipChangedListener(android.content.ClipboardManager.OnPrimaryClipChangedListener a0) {
    }

    public void removePrimaryClipChangedListener(android.content.ClipboardManager.OnPrimaryClipChangedListener a0) {
    }

    public java.lang.CharSequence getText() {
        return null;
    }

    public void setText(java.lang.CharSequence a0) {
    }

    public boolean hasText() {
        return false;
    }

    public interface OnPrimaryClipChangedListener {

        default void onPrimaryClipChanged() {
        }
    }
}
