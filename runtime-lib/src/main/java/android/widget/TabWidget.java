package android.widget;

/**
 * Guest 侧 android.widget.TabWidget（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class TabWidget extends android.widget.LinearLayout implements android.view.View.OnFocusChangeListener {
    private int mSelectedTab = -1;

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
        return a1;
    }

    public android.view.View getChildTabViewAt(int a0) {
        if (a0 < 0 || a0 >= getChildCount()) return null;
        return getChildAt(a0);
    }

    public int getTabCount() {
        return getChildCount();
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

    @Override
    protected void onDraw(android.graphics.Canvas canvas) {
        super.onDraw(canvas);
        if (canvas == null || mSelectedTab < 0 || mSelectedTab >= getTabCount()) return;
        float density = 1f;
        if (getContext() != null && getContext().getResources() != null) {
            float d = getContext().getResources().getDisplayMetrics().density;
            if (d > 0f) density = d;
        }
        int accent = android.content.VmContext.themeColorAttribute(
                getContext(), 0x01010435);
        if (accent == 0) accent = 0xFF008577;
        android.graphics.Paint paint = new android.graphics.Paint();
        paint.setColor(accent);
        int bottomInset = Math.round(4f * density);
        int lineHeight = Math.round(2f * density);
        float bottom = getHeight() - bottomInset;
        float left = getPaddingLeft();
        float right = getWidth() - getPaddingRight();
        canvas.drawRect(left, bottom - lineHeight, right, bottom, paint);
    }

    public void setCurrentTab(int index) {
        if (index < 0 || index >= getTabCount() || index == mSelectedTab) return;
        if (mSelectedTab >= 0) {
            android.view.View old = getChildTabViewAt(mSelectedTab);
            if (old != null) old.setSelected(false);
        }
        mSelectedTab = index;
        android.view.View now = getChildTabViewAt(index);
        if (now != null) now.setSelected(true);
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }

    public void focusCurrentTab(int a0) {
    }

    public void setEnabled(boolean a0) {
    }

    public void addView(android.view.View child) {
        if (child == null) return;
        if (child.getLayoutParams() == null) {
            child.setLayoutParams(new LinearLayout.LayoutParams(
                    0, LayoutParams.MATCH_PARENT, 1.0f));
        }
        child.setFocusable(true);
        super.addView(child);
    }

    public void removeAllViews() {
        super.removeAllViews();
        mSelectedTab = -1;
    }

    public android.view.PointerIcon onResolvePointerIcon(android.view.MotionEvent a0, int a1) {
        return null;
    }

    public void onFocusChange(android.view.View a0, boolean a1) {
    }
}
