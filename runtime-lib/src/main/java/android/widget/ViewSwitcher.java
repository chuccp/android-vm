package android.widget;

/**
 * Guest 侧 android.widget.ViewSwitcher（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ViewSwitcher extends android.widget.ViewAnimator {

    public ViewSwitcher(android.content.Context a0) {
        super(a0);
    }

    public ViewSwitcher(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public void addView(android.view.View a0, int a1, android.view.ViewGroup.LayoutParams a2) {
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }

    public android.view.View getNextView() {
        return null;
    }

    public void setFactory(android.widget.ViewSwitcher.ViewFactory a0) {
    }

    public void reset() {
    }

    public interface ViewFactory {

        default android.view.View makeView() {
            return null;
        }
    }
}
