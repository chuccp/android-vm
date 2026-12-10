package android.widget;

import android.content.Context;
import android.graphics.Rect;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

public class HorizontalScrollView extends FrameLayout {
    private boolean mFillViewport;
    private boolean mSmoothScrollingEnabled = true;
    private int mLastMotionX;
    private boolean mIsBeingDragged;

    public HorizontalScrollView(Context context) {
        super(context);
    }

    public HorizontalScrollView(Context context, AttributeSet attrs) {
        this(context);
    }

    public HorizontalScrollView(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context);
    }

    public HorizontalScrollView(Context context, AttributeSet attrs, int defStyleAttr,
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

    public void setSmoothScrollingEnabled(boolean enabled) {
        mSmoothScrollingEnabled = enabled;
    }

    public boolean isSmoothScrollingEnabled() {
        return mSmoothScrollingEnabled;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
        if (!mFillViewport || MeasureSpec.getMode(widthMeasureSpec) == MeasureSpec.UNSPECIFIED
                || getChildCount() == 0) {
            return;
        }
        View child = getChildAt(0);
        int available = getMeasuredWidth() - getPaddingLeft() - getPaddingRight();
        if (child.getMeasuredWidth() < available) {
            FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) child.getLayoutParams();
            int childHeightSpec = getChildMeasureSpec(heightMeasureSpec,
                    getPaddingTop() + getPaddingBottom() + lp.topMargin + lp.bottomMargin,
                    lp.height);
            child.measure(MeasureSpec.makeMeasureSpec(available, MeasureSpec.EXACTLY),
                    childHeightSpec);
        }
    }

    @Override
    public void scrollTo(int x, int y) {
        x = Math.max(0, Math.min(x, getScrollRange()));
        if (x != getScrollX() || y != getScrollY()) super.scrollTo(x, 0);
    }

    public void smoothScrollTo(int x, int y) {
        scrollTo(x, y);
    }

    public void smoothScrollBy(int dx, int dy) {
        scrollBy(dx, dy);
    }

    public boolean fullScroll(int direction) {
        smoothScrollTo(direction == View.FOCUS_RIGHT ? getScrollRange() : 0, 0);
        return true;
    }

    public boolean pageScroll(int direction) {
        int width = Math.max(1, getWidth() - getPaddingLeft() - getPaddingRight());
        smoothScrollTo(getScrollX() + (direction == View.FOCUS_RIGHT ? width : -width), 0);
        return true;
    }

    public boolean arrowScroll(int direction) {
        int amount = getMaxScrollAmount();
        smoothScrollTo(getScrollX() + (direction == View.FOCUS_RIGHT ? amount : -amount), 0);
        return true;
    }

    public int getMaxScrollAmount() {
        return Math.max(0, getWidth() - getPaddingLeft() - getPaddingRight());
    }

    public int getScrollRange() {
        if (getChildCount() == 0) return 0;
        View child = getChildAt(0);
        return Math.max(0,
                child.getWidth() - (getWidth() - getPaddingLeft() - getPaddingRight()));
    }

    @Override
    public boolean canScrollHorizontally(int direction) {
        if (direction < 0) return getScrollX() > 0;
        if (direction > 0) return getScrollX() < getScrollRange();
        return getScrollRange() > 0;
    }

    @Override
    public boolean onInterceptTouchEvent(MotionEvent ev) {
        if (ev.getActionMasked() == MotionEvent.ACTION_DOWN) {
            mLastMotionX = (int) ev.getX();
            mIsBeingDragged = false;
        } else if (ev.getActionMasked() == MotionEvent.ACTION_MOVE
                && Math.abs(ev.getX() - mLastMotionX) > 8 && getScrollRange() > 0) {
            mIsBeingDragged = true;
        }
        return mIsBeingDragged;
    }

    @Override
    public boolean onTouchEvent(MotionEvent ev) {
        if (!isEnabled()) return false;
        switch (ev.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                mLastMotionX = (int) ev.getX();
                return true;
            case MotionEvent.ACTION_MOVE:
                int x = (int) ev.getX();
                scrollBy(mLastMotionX - x, 0);
                mLastMotionX = x;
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
            case KeyEvent.KEYCODE_DPAD_LEFT:
            case KeyEvent.KEYCODE_PAGE_UP:
                return arrowScroll(View.FOCUS_LEFT);
            case KeyEvent.KEYCODE_DPAD_RIGHT:
            case KeyEvent.KEYCODE_PAGE_DOWN:
                return arrowScroll(View.FOCUS_RIGHT);
            case KeyEvent.KEYCODE_MOVE_HOME:
                return fullScroll(View.FOCUS_LEFT);
            case KeyEvent.KEYCODE_MOVE_END:
                return fullScroll(View.FOCUS_RIGHT);
            default:
                return false;
        }
    }

    @Override
    public boolean requestChildRectangleOnScreen(View child, Rect rectangle,
                                                 boolean immediate) {
        offsetDescendantRectToMyCoords(child, rectangle);
        int delta = 0;
        if (rectangle.left < getScrollX()) delta = rectangle.left - getScrollX();
        else if (rectangle.right > getScrollX() + getWidth()) {
            delta = rectangle.right - getScrollX() - getWidth();
        }
        if (delta != 0) {
            scrollBy(delta, 0);
            return true;
        }
        return false;
    }

    @Override
    public CharSequence getAccessibilityClassName() {
        return HorizontalScrollView.class.getName();
    }
}
