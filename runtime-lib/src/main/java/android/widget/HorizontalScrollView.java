package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.View;

/**
 * Guest 侧 android.widget.HorizontalScrollView（lib owner）。
 *
 * <p>测量/布局复用 {@link FrameLayout} 语义；触摸滚动对齐 AOSP：
 * touch slop 起拖 + 跟手滚动 + VelocityTracker/OverScroller 惯性。
 */
public class HorizontalScrollView extends FrameLayout {

    private LegacyDragScroller mDrag;
    private boolean mFillViewport;
    private boolean mSmoothScrollingEnabled = true;

    public HorizontalScrollView(Context context) {
        super(context);
    }

    public HorizontalScrollView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public HorizontalScrollView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public HorizontalScrollView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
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

    public boolean isFillViewportEnabled() {
        return mFillViewport;
    }

    private LegacyDragScroller drag() {
        if (mDrag == null) mDrag = new LegacyDragScroller(this, true);
        return mDrag;
    }

    private int maxScrollX() {
        int contentWidth = 0;
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (child == null || child.getVisibility() == GONE) continue;
            contentWidth = Math.max(contentWidth, child.getRight() + getPaddingRight());
        }
        return Math.max(0, contentWidth - getWidth());
    }

    @Override
    public void scrollTo(int x, int y) {
        if (x < 0) x = 0;
        int max = maxScrollX();
        if (x > max) x = max;
        super.scrollTo(x, y);
    }

    @Override
    public boolean canScrollHorizontally(int direction) {
        if (direction < 0) return getScrollX() > 0;
        if (direction > 0) return getScrollX() < maxScrollX();
        return false;
    }

    @Override
    public boolean onInterceptTouchEvent(MotionEvent ev) {
        return drag().onInterceptTouchEvent(ev);
    }

    @Override
    public boolean onTouchEvent(MotionEvent ev) {
        return drag().onTouchEvent(ev);
    }

    @Override
    public void computeScroll() {
        if (mDrag != null) mDrag.computeScroll();
    }

    public void smoothScrollTo(int x, int y) {
        scrollTo(x, y);
    }

    public void smoothScrollBy(int dx, int dy) {
        scrollBy(dx, dy);
    }
}
