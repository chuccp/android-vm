package android.widget;

/**
 * Guest 侧 android.widget.AdapterViewFlipper（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AdapterViewFlipper extends android.widget.AdapterViewAnimator {

    public AdapterViewFlipper(android.content.Context a0) {
        super(a0);
    }

    public AdapterViewFlipper(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public AdapterViewFlipper(android.content.Context a0, android.util.AttributeSet a1, int a2) {
        super(a0);
    }

    public AdapterViewFlipper(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
        super(a0);
    }

    public void onAttachedToWindow() {
    }

    public void onDetachedFromWindow() {
    }

    public void onWindowVisibilityChanged(int a0) {
    }

    public void setAdapter(android.widget.Adapter a0) {
    }

    public int getFlipInterval() {
        return 0;
    }

    public void setFlipInterval(int a0) {
    }

    public void startFlipping() {
    }

    public void stopFlipping() {
    }

    public void showNext() {
    }

    public void showPrevious() {
    }

    public boolean isFlipping() {
        return false;
    }

    public void setAutoStart(boolean a0) {
    }

    public boolean isAutoStart() {
        return false;
    }

    public void fyiWillBeAdvancedByHostKThx() {
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }
}
