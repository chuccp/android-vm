package android.widget;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.View;

/** Selectable row of tab indicator views. */
public class TabWidget extends LinearLayout implements View.OnFocusChangeListener {
    private int mCurrentTab = -1;
    private boolean mStripEnabled = true;
    private Drawable mLeftStrip;
    private Drawable mRightStrip;
    private Drawable mDivider;

    public TabWidget(Context context) { this(context, null); }
    public TabWidget(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public TabWidget(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }
    public TabWidget(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        setOrientation(HORIZONTAL);
    }

    @Override public void addView(View child) {
        child.setOnFocusChangeListener(this);
        super.addView(child);
    }
    @Override public void childDrawableStateChanged(View child) { invalidate(); }
    @Override public void dispatchDraw(android.graphics.Canvas canvas) { super.dispatchDraw(canvas); }
    public void focusCurrentTab(int index) {
        if (index >= 0 && index < getTabCount()) getChildTabViewAt(index).requestFocus();
    }
    @Override public CharSequence getAccessibilityClassName() { return TabWidget.class.getName(); }
    protected int getChildDrawingOrder(int childCount, int i) {
        if (mCurrentTab < 0 || mCurrentTab >= childCount) return i;
        if (i == childCount - 1) return mCurrentTab;
        return i >= mCurrentTab ? i + 1 : i;
    }
    public View getChildTabViewAt(int index) { return getChildAt(index); }
    public Drawable getLeftStripDrawable() { return mLeftStrip; }
    public Drawable getRightStripDrawable() { return mRightStrip; }
    public int getTabCount() { return getChildCount(); }
    public boolean isStripEnabled() { return mStripEnabled; }
    public void onFocusChange(View v, boolean hasFocus) {
        if (!hasFocus) return;
        for (int i = 0; i < getTabCount(); i++) {
            if (getChildTabViewAt(i) == v) {
                setCurrentTab(i);
                break;
            }
        }
    }
    public android.view.PointerIcon onResolvePointerIcon(
            android.view.MotionEvent event, int pointerIndex) {
        return android.view.PointerIcon.getSystemIcon(getContext(),
                android.view.PointerIcon.TYPE_HAND);
    }
    @Override protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        if (mLeftStrip != null) mLeftStrip.setBounds(0, 0, mLeftStrip.getIntrinsicWidth(), h);
        if (mRightStrip != null) {
            int stripWidth = mRightStrip.getIntrinsicWidth();
            mRightStrip.setBounds(w - stripWidth, 0, w, h);
        }
    }

    public void setCurrentTab(int index) {
        mCurrentTab = index >= 0 && index < getTabCount() ? index : -1;
        for (int i = 0; i < getTabCount(); i++) {
            getChildTabViewAt(i).setSelected(i == mCurrentTab);
        }
        invalidate();
    }
    public void setDividerDrawable(Drawable drawable) { mDivider = drawable; }
    public void setDividerDrawable(int resId) {
        mDivider = getContext().getResources().getDrawable(resId, getContext().getTheme());
    }
    public void setLeftStripDrawable(Drawable drawable) { mLeftStrip = drawable; }
    public void setLeftStripDrawable(int resId) {
        mLeftStrip = getContext().getResources().getDrawable(resId, getContext().getTheme());
    }
    public void setRightStripDrawable(Drawable drawable) { mRightStrip = drawable; }
    public void setRightStripDrawable(int resId) {
        mRightStrip = getContext().getResources().getDrawable(resId, getContext().getTheme());
    }
    public void setStripEnabled(boolean enabled) { mStripEnabled = enabled; invalidate(); }
    @Override public void setEnabled(boolean enabled) {
        super.setEnabled(enabled);
        for (int i = 0; i < getTabCount(); i++) getChildTabViewAt(i).setEnabled(enabled);
    }
    @Override public void removeAllViews() { super.removeAllViews(); mCurrentTab = -1; }
}
