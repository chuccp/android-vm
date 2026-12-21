package android.widget;

import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;

/**
 * 运行时壳滚动容器（android.widget.ScrollView / HorizontalScrollView / AbsListView）
 * 共用的 AOSP 风格拖拽 + 惯性滚动处理器。
 *
 * <p>对齐 AOSP 语义：DOWN 记录起点 → MOVE 超过 touch slop 才进入拖拽并跟手滚动 →
 * UP 用 VelocityTracker 求速度并 fling → computeScroll 由 OverScroller 逐帧推进。
 * 真实 androidx 控件（RecyclerView / NestedScrollView 等随 APK 携带）自带触摸实现，
 * 不经过这里。
 */
final class LegacyDragScroller {

    private final View mView;
    private final boolean mHorizontal;
    private final int mTouchSlop;
    private final int mMinFlingVelocity;
    private final int mMaxFlingVelocity;
    private final OverScroller mScroller;
    private VelocityTracker mTracker;
    private int mLastX;
    private int mLastY;
    private int mActivePointerId = -1;
    private boolean mIsBeingDragged;
    private boolean mIsUnableToDrag;

    LegacyDragScroller(View view, boolean horizontal) {
        mView = view;
        mHorizontal = horizontal;
        ViewConfiguration vc = ViewConfiguration.get(view.getContext());
        int slop = vc != null ? vc.getScaledTouchSlop() : 8;
        mTouchSlop = Math.max(1, slop);
        int minFling = vc != null ? vc.getScaledMinimumFlingVelocity() : 50;
        int maxFling = vc != null ? vc.getScaledMaximumFlingVelocity() : 8000;
        mMinFlingVelocity = Math.max(1, minFling);
        mMaxFlingVelocity = Math.max(mMinFlingVelocity, maxFling);
        mScroller = new OverScroller(view.getContext());
    }

    private void initOrResetVelocityTracker() {
        if (mTracker == null) {
            mTracker = VelocityTracker.obtain();
        } else {
            mTracker.clear();
        }
    }

    private void initVelocityTrackerIfNotExists() {
        if (mTracker == null) {
            mTracker = VelocityTracker.obtain();
        }
    }

    private void endDrag() {
        mIsBeingDragged = false;
        mIsUnableToDrag = false;
        mActivePointerId = -1;
        if (mTracker != null) {
            mTracker.recycle();
            mTracker = null;
        }
    }

    /** 供滚动容器 onInterceptTouchEvent 调用。 */
    boolean onInterceptTouchEvent(MotionEvent ev) {
        final int action = ev.getActionMasked();
        if (action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_UP) {
            endDrag();
            return false;
        }
        if (action == MotionEvent.ACTION_DOWN) {
            mActivePointerId = ev.getPointerId(0);
            initOrResetVelocityTracker();
            if (mTracker != null) mTracker.addMovement(ev);
            mIsBeingDragged = !mScroller.isFinished();
            mIsUnableToDrag = false;
            if (mIsBeingDragged) mScroller.abortAnimation();
            mLastX = (int) ev.getX();
            mLastY = (int) ev.getY();
            return false;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            if (mIsUnableToDrag) return false;
            final int idx = ev.findPointerIndex(mActivePointerId);
            if (idx < 0) return mIsBeingDragged;
            final int x = (int) ev.getX(idx);
            final int y = (int) ev.getY(idx);
            final int dx = Math.abs(x - mLastX);
            final int dy = Math.abs(y - mLastY);
            final int delta = mHorizontal ? dx : dy;
            final int other = mHorizontal ? dy : dx;
            if (delta > mTouchSlop && delta > other) {
                mIsBeingDragged = true;
                mLastX = x;
                mLastY = y;
                if (mTracker != null) mTracker.clear();
                return true;
            }
            if (other > mTouchSlop) {
                mIsUnableToDrag = true;
            }
        }
        return mIsBeingDragged;
    }

    /** 供滚动容器 onTouchEvent 调用。 */
    boolean onTouchEvent(MotionEvent ev) {
        initVelocityTrackerIfNotExists();
        if (mTracker != null) mTracker.addMovement(ev);
        final int action = ev.getActionMasked();
        switch (action) {
            case MotionEvent.ACTION_DOWN: {
                mActivePointerId = ev.getPointerId(0);
                mIsBeingDragged = !mScroller.isFinished();
                if (mIsBeingDragged) mScroller.abortAnimation();
                mLastX = (int) ev.getX();
                mLastY = (int) ev.getY();
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                final int idx = ev.findPointerIndex(mActivePointerId);
                if (idx < 0) return true;
                final int x = (int) ev.getX(idx);
                final int y = (int) ev.getY(idx);
                if (!mIsBeingDragged) {
                    final int dx = Math.abs(x - mLastX);
                    final int dy = Math.abs(y - mLastY);
                    final int delta = mHorizontal ? dx : dy;
                    final int other = mHorizontal ? dy : dx;
                    if (delta > mTouchSlop && delta > other) {
                        mIsBeingDragged = true;
                        // 起拖：越过 slop 的这段位移不滚动（AOSP 语义），自当前位置起跟手。
                        mLastX = x;
                        mLastY = y;
                    }
                    return true;
                }
                final int scrollDX = mLastX - x;
                final int scrollDY = mLastY - y;
                mLastX = x;
                mLastY = y;
                if (mHorizontal) {
                    mView.scrollBy(scrollDX, 0);
                } else {
                    mView.scrollBy(0, scrollDY);
                }
                return true;
            }
            case MotionEvent.ACTION_UP: {
                if (mIsBeingDragged) {
                    if (mTracker != null) {
                        mTracker.computeCurrentVelocity(1000, mMaxFlingVelocity);
                        final float velocity = mHorizontal
                                ? mTracker.getXVelocity(mActivePointerId)
                                : mTracker.getYVelocity(mActivePointerId);
                        if (Math.abs(velocity) > mMinFlingVelocity) {
                            fling(-(int) velocity);
                        }
                    }
                }
                endDrag();
                return true;
            }
            case MotionEvent.ACTION_CANCEL: {
                if (mIsBeingDragged) {
                    mScroller.abortAnimation();
                }
                endDrag();
                return true;
            }
            case MotionEvent.ACTION_POINTER_UP: {
                final int pointerIndex = ev.getActionIndex();
                final int pointerId = ev.getPointerId(pointerIndex);
                if (pointerId == mActivePointerId) {
                    final int newPointerIndex = pointerIndex == 0 ? 1 : 0;
                    if (newPointerIndex < ev.getPointerCount()) {
                        mActivePointerId = ev.getPointerId(newPointerIndex);
                        mLastX = (int) ev.getX(newPointerIndex);
                        mLastY = (int) ev.getY(newPointerIndex);
                    }
                }
                return true;
            }
            default:
                return true;
        }
    }

    /** 供滚动容器 computeScroll 调用。 */
    void computeScroll() {
        if (mScroller.computeScrollOffset()) {
            final int currX = mScroller.getCurrX();
            final int currY = mScroller.getCurrY();
            if (currX != mView.getScrollX() || currY != mView.getScrollY()) {
                mView.scrollTo(currX, currY);
            }
            mView.postInvalidateOnAnimation();
        }
    }

    private void fling(int velocity) {
        if (mHorizontal) {
            mScroller.fling(mView.getScrollX(), 0, velocity, 0,
                    Integer.MIN_VALUE, Integer.MAX_VALUE, 0, 0);
        } else {
            mScroller.fling(0, mView.getScrollY(), 0, velocity,
                    0, 0, Integer.MIN_VALUE, Integer.MAX_VALUE);
        }
        mView.postInvalidateOnAnimation();
    }
}