package android.widget;

/**
 * Guest 侧 android.widget.ViewAnimator（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ViewAnimator extends android.widget.FrameLayout {

    public ViewAnimator(android.content.Context a0) {
        super(a0);
    }

    public ViewAnimator(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public void setDisplayedChild(int a0) {
    }

    public int getDisplayedChild() {
        return 0;
    }

    public void showNext() {
    }

    public void showPrevious() {
    }

    public void addView(android.view.View a0, int a1, android.view.ViewGroup.LayoutParams a2) {
    }

    public void removeAllViews() {
    }

    public void removeView(android.view.View a0) {
    }

    public void removeViewAt(int a0) {
    }

    public void removeViewInLayout(android.view.View a0) {
    }

    public void removeViews(int a0, int a1) {
    }

    public void removeViewsInLayout(int a0, int a1) {
    }

    public android.view.View getCurrentView() {
        return null;
    }

    public android.view.animation.Animation getInAnimation() {
        return null;
    }

    public void setInAnimation(android.view.animation.Animation a0) {
    }

    public android.view.animation.Animation getOutAnimation() {
        return null;
    }

    public void setOutAnimation(android.view.animation.Animation a0) {
    }

    public void setInAnimation(android.content.Context a0, int a1) {
    }

    public void setOutAnimation(android.content.Context a0, int a1) {
    }

    public boolean getAnimateFirstView() {
        return false;
    }

    public void setAnimateFirstView(boolean a0) {
    }

    public int getBaseline() {
        return 0;
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }
}
