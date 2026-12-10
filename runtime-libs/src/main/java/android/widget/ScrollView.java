package android.widget;

import android.content.Context;
import android.graphics.Rect;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

public class ScrollView extends FrameLayout {
    private boolean mFillViewport;
    private boolean mSmoothScrollingEnabled = true;
    private int mLastMotionY;
    private boolean mIsBeingDragged;

    public ScrollView(Context context) {
        super(context);
    }

    public ScrollView(Context context, AttributeSet attrs) {
        this(context);
    }

    public ScrollView(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public ScrollView(Context context, AttributeSet attrs, int defStyleAttr,
                      int defStyleRes) {
        this(context);
    }

    public void setFillViewport(boolean fillViewport) {
        if (mFillViewport != fillViewport) {
            mFillViewport = fillViewport;
            requestLayout();
        }
    }

    public boolean isFillViewport() {
        return mFillViewport;
    }

    public void setSmoothScrollingEnabled(boolean smoothScrollingEnabled) {
        mSmoothScrollingEnabled = smoothScrollingEnabled;
    }

    public boolean isSmoothScrollingEnabled() {
        return mSmoothScrollingEnabled;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
        if (!mFillViewport || MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.UNSPECIFIED
                || getChildCount() == 0) {
            return;
        }
        View child = getChildAt(0);
        int available = getMeasuredHeight() - getPaddingTop() - getPaddingBottom();
        if (child.getMeasuredHeight() < available) {
            FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) child.getLayoutParams();
            int childWidthSpec = getChildMeasureSpec(widthMeasureSpec,
                    getPaddingLeft() + getPaddingRight() + lp.leftMargin + lp.rightMargin,
                    lp.width);
            child.measure(childWidthSpec,
                    MeasureSpec.makeMeasureSpec(available, MeasureSpec.EXACTLY));
        }
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        super.onLayout(changed, l, t, r, b);
        scrollTo(getScrollX(), getScrollY());
    }

    @Override
    public void scrollTo(int x, int y) {
        y = Math.max(0, Math.min(y, getScrollRange()));
        if (x != getScrollX() || y != getScrollY()) {
            super.scrollTo(0, y);
        }
    }

    public void smoothScrollTo(int x, int y) {
        scrollTo(x, y);
    }

    public void smoothScrollBy(int dx, int dy) {
        scrollBy(dx, dy);
    }

    public boolean fullScroll(int direction) {
        int target = direction == View.FOCUS_DOWN ? getScrollRange() : 0;
        smoothScrollTo(0, target);
        return true;
    }

    public boolean pageScroll(int direction) {
        int height = Math.max(1, getHeight() - getPaddingTop() - getPaddingBottom());
        int target = getScrollY() + (direction == View.FOCUS_DOWN ? height : -height);
        smoothScrollTo(0, target);
        return true;
    }

    public boolean arrowScroll(int direction) {
        int amount = getMaxScrollAmount();
        int target = getScrollY() + (direction == View.FOCUS_DOWN ? amount : -amount);
        smoothScrollTo(0, target);
        return true;
    }

    public int getMaxScrollAmount() {
        return Math.max(0, getHeight() - getPaddingTop() - getPaddingBottom());
    }

    public int getScrollRange() {
        if (getChildCount() == 0) return 0;
        View child = getChildAt(0);
        return Math.max(0,
                child.getHeight() - (getHeight() - getPaddingTop() - getPaddingBottom()));
    }

    @Override
    public boolean canScrollVertically(int direction) {
        if (direction < 0) return getScrollY() > 0;
        if (direction > 0) return getScrollY() < getScrollRange();
        return getScrollRange() > 0;
    }

    @Override
    public boolean onInterceptTouchEvent(MotionEvent ev) {
        if (ev.getActionMasked() == MotionEvent.ACTION_DOWN) {
            mLastMotionY = (int) ev.getY();
            mIsBeingDragged = false;
        } else if (ev.getActionMasked() == MotionEvent.ACTION_MOVE
                && Math.abs(ev.getY() - mLastMotionY) > 8 && getScrollRange() > 0) {
            mIsBeingDragged = true;
        }
        return mIsBeingDragged;
    }

    @Override
    public boolean onTouchEvent(MotionEvent ev) {
        if (!isEnabled()) return false;
        switch (ev.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                mLastMotionY = (int) ev.getY();
                return true;
            case MotionEvent.ACTION_MOVE:
                int y = (int) ev.getY();
                scrollBy(0, mLastMotionY - y);
                mLastMotionY = y;
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                mIsBeingDragged = false;
                return true;
            default:
                return super.onTouchEvent(ev);
        }
    }

    public boolean executeKeyEvent(KeyEvent event) {
        if (event.getAction() != KeyEvent.ACTION_DOWN) return false;
        switch (event.getKeyCode()) {
            case KeyEvent.KEYCODE_DPAD_UP:
            case KeyEvent.KEYCODE_PAGE_UP:
                return arrowScroll(View.FOCUS_UP);
            case KeyEvent.KEYCODE_DPAD_DOWN:
            case KeyEvent.KEYCODE_PAGE_DOWN:
                return arrowScroll(View.FOCUS_DOWN);
            case KeyEvent.KEYCODE_MOVE_HOME:
                return fullScroll(View.FOCUS_UP);
            case KeyEvent.KEYCODE_MOVE_END:
                return fullScroll(View.FOCUS_DOWN);
            default:
                return false;
        }
    }

    @Override
    public boolean requestChildRectangleOnScreen(View child, Rect rectangle,
                                                 boolean immediate) {
        Rect local = new Rect(rectangle);
        child.getDrawingRect(local);
        offsetDescendantRectToMyCoords(child, rectangle);
        int delta = 0;
        if (rectangle.top < getScrollY()) delta = rectangle.top - getScrollY();
        else if (rectangle.bottom > getScrollY() + getHeight()) {
            delta = rectangle.bottom - getScrollY() - getHeight();
        }
        if (delta != 0) {
            scrollBy(0, delta);
            return true;
        }
        return false;
    }

    @Override
    public CharSequence getAccessibilityClassName() {
        return ScrollView.class.getName();
    }
}
