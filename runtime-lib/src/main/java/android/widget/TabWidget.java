package android.widget;

/**
 * Guest 侧 android.widget.TabWidget（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TabWidget extends android.widget.LinearLayout implements android.view.View.OnFocusChangeListener {

    public TabWidget(android.content.Context a0) {
        super(a0);
    }

    public TabWidget(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public TabWidget(android.content.Context a0, android.util.AttributeSet a1, int a2) {
        super(a0);
    }

    public TabWidget(android.content.Context a0, android.util.AttributeSet a1, int a2, int a3) {
        super(a0);
    }

    public void onSizeChanged(int a0, int a1, int a2, int a3) {
    }

    public int getChildDrawingOrder(int a0, int a1) {
        return 0;
    }

    public android.view.View getChildTabViewAt(int a0) {
        return null;
    }

    public int getTabCount() {
        return 0;
    }

    public void setDividerDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void setDividerDrawable(int a0) {
    }

    public void setLeftStripDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void setLeftStripDrawable(int a0) {
    }

    public android.graphics.drawable.Drawable getLeftStripDrawable() {
        return null;
    }

    public void setRightStripDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void setRightStripDrawable(int a0) {
    }

    public android.graphics.drawable.Drawable getRightStripDrawable() {
        return null;
    }

    public void setStripEnabled(boolean a0) {
    }

    public boolean isStripEnabled() {
        return false;
    }

    public void childDrawableStateChanged(android.view.View a0) {
    }

    public void dispatchDraw(android.graphics.Canvas a0) {
    }

    public void setCurrentTab(int a0) {
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }

    public void focusCurrentTab(int a0) {
    }

    public void setEnabled(boolean a0) {
    }

    public void addView(android.view.View a0) {
    }

    public void removeAllViews() {
    }

    public android.view.PointerIcon onResolvePointerIcon(android.view.MotionEvent a0, int a1) {
        return null;
    }

    public void onFocusChange(android.view.View a0, boolean a1) {
    }
}
