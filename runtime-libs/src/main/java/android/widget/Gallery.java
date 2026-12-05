package android.widget;

import android.content.Context;
import android.graphics.Rect;
import android.util.AttributeSet;
import android.view.GestureDetector;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

/** Deprecated horizontal spinner with touch selection and keyboard navigation. */
public class Gallery extends AbsSpinner implements GestureDetector.OnGestureListener {
    private final GestureDetector mGestureDetector;
    private int mSpacing;
    private int mGravity = android.view.Gravity.CENTER;
    private boolean mCallbackDuringFling = true;
    private float mUnselectedAlpha = 0.5f;
    private int mAnimationDuration = 400;

    public Gallery(Context context) { this(context, null); }
    public Gallery(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public Gallery(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }
    public Gallery(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        mGestureDetector = new GestureDetector(context, this);
    }

    public void setSpacing(int spacing) { mSpacing = spacing; requestLayout(); }
    public void setGravity(int gravity) { mGravity = gravity; requestLayout(); }
    public void setAnimationDuration(int duration) {
        mAnimationDuration = Math.max(0, duration);
    }
    public void setCallbackDuringFling(boolean callback) { mCallbackDuringFling = callback; }
    public void setUnselectedAlpha(float alpha) { mUnselectedAlpha = alpha; invalidate(); }
    public boolean dispatchKeyEvent(KeyEvent event) { return super.dispatchKeyEvent(event); }
    protected void dispatchSetPressed(boolean pressed) {
        for (int i = 0; i < getChildCount(); i++) getChildAt(i).setPressed(pressed);
    }
    public void dispatchSetSelected(boolean selected) {
        for (int i = 0; i < getChildCount(); i++) getChildAt(i).setSelected(selected);
    }
    public CharSequence getAccessibilityClassName() { return Gallery.class.getName(); }
    protected int getChildDrawingOrder(int childCount, int i) { return i; }
    protected ViewGroup.LayoutParams generateDefaultLayoutParams() {
        return new ViewGroup.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }
    public ViewGroup.LayoutParams generateLayoutParams(AttributeSet attrs) {
        return new ViewGroup.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }
    protected boolean checkLayoutParams(ViewGroup.LayoutParams p) { return p != null; }

    @Override public boolean onTouchEvent(MotionEvent event) {
        boolean consumed = mGestureDetector.onTouchEvent(event);
        if (event.getActionMasked() == MotionEvent.ACTION_UP) {
            int position = pointToPosition((int) event.getX(), (int) event.getY());
            if (position < 0) {
                int childWidth = getChildCount() == 0 ? getWidth() : getChildAt(0).getWidth();
                position = Math.max(0, (int) ((event.getX() + getScrollX())
                        / Math.max(1, childWidth + mSpacing)));
            }
            setSelection(position);
        }
        return consumed || true;
    }

    @Override public boolean onDown(MotionEvent e) { return true; }
    @Override public void onShowPress(MotionEvent e) { }
    @Override public boolean onSingleTapUp(MotionEvent e) { return true; }
    @Override public boolean onScroll(MotionEvent e1, MotionEvent e2, float dx, float dy) {
        scrollBy(Math.round(dx), 0);
        return true;
    }
    @Override public void onLongPress(MotionEvent e) { performLongClick(); }
    @Override public boolean onFling(MotionEvent e1, MotionEvent e2, float vx, float vy) {
        if (!mCallbackDuringFling) return true;
        int delta = vx > 0 ? -1 : 1;
        setSelection(Math.max(0, Math.min(getCount() - 1, getSelectedItemPosition() + delta)));
        return true;
    }

    @Override public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_DPAD_LEFT) {
            setSelection(Math.max(0, getSelectedItemPosition() - 1));
            return true;
        }
        if (keyCode == KeyEvent.KEYCODE_DPAD_RIGHT) {
            setSelection(Math.min(getCount() - 1, getSelectedItemPosition() + 1));
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }
    @Override public boolean onKeyUp(int keyCode, KeyEvent event) { return super.onKeyUp(keyCode, event); }
    protected void onFocusChanged(boolean gain, int direction, Rect previous) {
        super.onFocusChanged(gain, direction, previous);
    }
    protected boolean getChildStaticTransformation(View child, android.view.animation.Transformation t) {
        child.setAlpha(child == getSelectedView() ? 1f : mUnselectedAlpha);
        return true;
    }
    protected android.view.ContextMenu.ContextMenuInfo getContextMenuInfo() { return null; }

    @Override public boolean showContextMenu() { return super.showContextMenu(); }
    @Override public boolean showContextMenu(float x, float y) {
        return super.showContextMenu(x, y);
    }
    @Override public boolean showContextMenuForChild(View originalView) {
        return super.showContextMenuForChild(originalView);
    }
    @Override public boolean showContextMenuForChild(View originalView, float x, float y) {
        return super.showContextMenuForChild(originalView, x, y);
    }
}
