package android.widget;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

/** Vertical or horizontal handle/content drawer with animated open and close. */
public class SlidingDrawer extends ViewGroup {
    public static final int ORIENTATION_HORIZONTAL = 0;
    public static final int ORIENTATION_VERTICAL = 1;

    public interface OnDrawerOpenListener { void onDrawerOpened(); }
    public interface OnDrawerCloseListener { void onDrawerClosed(); }
    public interface OnDrawerScrollListener {
        void onScrollStarted();
        void onScrollEnded();
    }

    private View mHandle;
    private View mContent;
    private int mOrientation = ORIENTATION_VERTICAL;
    private boolean mOpened;
    private boolean mAnimating;
    private boolean mLocked;
    private float mProgress;
    private OnDrawerOpenListener mOpenListener;
    private OnDrawerCloseListener mCloseListener;
    private OnDrawerScrollListener mScrollListener;

    public SlidingDrawer(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public SlidingDrawer(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }
    public SlidingDrawer(Context context, AttributeSet attrs, int defStyleAttr,
                         int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    @Override protected void onFinishInflate() {
        super.onFinishInflate();
        if (getChildCount() >= 2) {
            mContent = getChildAt(0);
            mHandle = getChildAt(1);
            mHandle.setOnClickListener(new OnClickListener() {
                @Override public void onClick(View v) { toggle(); }
            });
        }
    }

    public View getContent() { return mContent; }
    public View getHandle() { return mHandle; }
    public boolean isOpened() { return mOpened; }
    public boolean isMoving() { return mAnimating; }
    public void lock() { mLocked = true; }
    public void unlock() { mLocked = false; }
    public void setOnDrawerOpenListener(OnDrawerOpenListener listener) { mOpenListener = listener; }
    public void setOnDrawerCloseListener(OnDrawerCloseListener listener) { mCloseListener = listener; }
    public void setOnDrawerScrollListener(OnDrawerScrollListener listener) { mScrollListener = listener; }

    public void toggle() { if (mOpened) animateClose(); else animateOpen(); }
    public void open() { setProgress(1f); }
    public void close() { setProgress(0f); }
    public void animateOpen() { animateTo(1f); }
    public void animateClose() { animateTo(0f); }
    public void animateToggle() { if (mOpened) animateClose(); else animateOpen(); }

    private void animateTo(float target) {
        if (mLocked || mAnimating || target == mProgress) return;
        if (mScrollListener != null) mScrollListener.onScrollStarted();
        ValueAnimator animator = ValueAnimator.ofFloat(mProgress, target);
        animator.setDuration(250);
        mAnimating = true;
        animator.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override public void onAnimationUpdate(ValueAnimator animation) {
                setProgress((Float) animation.getAnimatedValue());
            }
        });
        animator.addListener(new android.animation.AnimatorListenerAdapter() {
            @Override public void onAnimationEnd(android.animation.Animator animation) {
                mAnimating = false;
                fireStateChanged();
                if (mScrollListener != null) mScrollListener.onScrollEnded();
            }
        });
        animator.start();
    }

    private void setProgress(float progress) {
        mProgress = Math.max(0f, Math.min(1f, progress));
        requestLayout();
        invalidate();
    }

    private void fireStateChanged() {
        boolean opened = mProgress >= 0.999f;
        if (opened == mOpened) return;
        mOpened = opened;
        if (opened && mOpenListener != null) mOpenListener.onDrawerOpened();
        if (!opened && mCloseListener != null) mCloseListener.onDrawerClosed();
    }

    @Override protected void onMeasure(int widthSpec, int heightSpec) {
        int width = MeasureSpec.getSize(widthSpec);
        int height = MeasureSpec.getSize(heightSpec);
        if (mHandle != null) mHandle.measure(
                MeasureSpec.makeMeasureSpec(width, MeasureSpec.AT_MOST),
                MeasureSpec.makeMeasureSpec(height, MeasureSpec.AT_MOST));
        if (mContent != null) mContent.measure(
                MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(height, MeasureSpec.EXACTLY));
        setMeasuredDimension(resolveSize(width, widthSpec), resolveSize(height, heightSpec));
    }

    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int width = r - l;
        int height = b - t;
        int handleHeight = mHandle == null ? 0 : mHandle.getMeasuredHeight();
        int contentHeight = Math.max(0, height - handleHeight);
        int offset = Math.round((1f - mProgress) * contentHeight);
        if (mContent != null) mContent.layout(0, offset, width, offset + contentHeight);
        if (mHandle != null) mHandle.layout(0, offset + contentHeight, width,
                offset + contentHeight + handleHeight);
        fireStateChanged();
    }

    @Override protected void dispatchDraw(Canvas canvas) { super.dispatchDraw(canvas); }
    @Override public boolean onInterceptTouchEvent(MotionEvent event) { return false; }
    @Override public boolean onTouchEvent(MotionEvent event) { return true; }
    @Override public CharSequence getAccessibilityClassName() { return SlidingDrawer.class.getName(); }
}
