package android.view;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;

/**
 * Guest-owned gesture recognizer following AOSP GestureDetector semantics.
 *
 * <p>Besides tap-up, this implements the delayed single-tap-confirmed and
 * double-tap state machine: touch listeners passed as {@link OnGestureListener}
 * that also implement {@link OnDoubleTapListener} (such as
 * {@link SimpleOnGestureListener}) are registered automatically, single taps
 * are confirmed after the double-tap timeout, and a second tap inside the
 * timeout/slop dispatches onDoubleTap instead of onSingleTapConfirmed.
 */
public class GestureDetector {
    public interface OnGestureListener {
        boolean onDown(MotionEvent e);
        void onShowPress(MotionEvent e);
        boolean onSingleTapUp(MotionEvent e);
        boolean onScroll(MotionEvent e1, MotionEvent e2, float distanceX,
                         float distanceY);
        void onLongPress(MotionEvent e);
        boolean onFling(MotionEvent e1, MotionEvent e2, float velocityX,
                        float velocityY);
    }

    public interface OnDoubleTapListener {
        boolean onSingleTapConfirmed(MotionEvent e);
        boolean onDoubleTap(MotionEvent e);
        boolean onDoubleTapEvent(MotionEvent e);
    }

    public static class SimpleOnGestureListener
            implements OnGestureListener, OnDoubleTapListener {
        public boolean onSingleTapUp(MotionEvent e) { return false; }
        public void onLongPress(MotionEvent e) { }
        public boolean onScroll(MotionEvent e1, MotionEvent e2,
                                float distanceX, float distanceY) {
            return false;
        }
        public boolean onFling(MotionEvent e1, MotionEvent e2,
                               float velocityX, float velocityY) {
            return false;
        }
        public void onShowPress(MotionEvent e) { }
        public boolean onDown(MotionEvent e) { return false; }
        public boolean onDoubleTap(MotionEvent e) { return false; }
        public boolean onDoubleTapEvent(MotionEvent e) { return false; }
        public boolean onSingleTapConfirmed(MotionEvent e) { return false; }
    }

    private static final int LONG_PRESS = 0;
    private static final int TAP = 1;
    private static final int SHOW_PRESS = 2;

    private final Handler mHandler;
    private final OnGestureListener mListener;
    private OnDoubleTapListener mDoubleTapListener;
    private boolean mLongpressEnabled = true;

    private boolean mStillDown;
    private boolean mDeferConfirmSingleTap;
    private boolean mInLongPress;
    private boolean mAlwaysInTapRegion;
    private boolean mIsDoubleTapping;
    private MotionEvent mCurrentDownEvent;
    private MotionEvent mPreviousUpEvent;
    private float mLastFocusX;
    private float mLastFocusY;
    private int mTouchSlopSquare;
    private int mDoubleTapSlopSquare;

    private class GestureHandler extends Handler {
        GestureHandler() {
            super(currentLooperOrMain());
        }

        GestureHandler(Looper looper) {
            super(looper);
        }

        @Override
        public void handleMessage(Message message) {
            switch (message.what) {
                case SHOW_PRESS:
                    mListener.onShowPress(mCurrentDownEvent);
                    break;
                case LONG_PRESS:
                    dispatchLongPress();
                    break;
                case TAP:
                    if (mDoubleTapListener != null) {
                        if (!mStillDown) {
                            mDoubleTapListener.onSingleTapConfirmed(mCurrentDownEvent);
                        } else {
                            mDeferConfirmSingleTap = true;
                        }
                    }
                    break;
                default:
                    break;
            }
        }
    }

    private static Looper currentLooperOrMain() {
        Looper looper = Looper.myLooper();
        return looper != null ? looper : Looper.getMainLooper();
    }

    @Deprecated
    public GestureDetector(OnGestureListener listener) {
        this(null, listener, null);
    }

    @Deprecated
    public GestureDetector(OnGestureListener listener, Handler handler) {
        this(null, listener, handler);
    }

    public GestureDetector(Context context, OnGestureListener listener) {
        this(context, listener, null);
    }

    public GestureDetector(Context context, OnGestureListener listener,
                           Handler handler) {
        this(context, listener, handler, true);
    }

    public GestureDetector(Context context, OnGestureListener listener,
                           Handler handler, boolean unused) {
        if (handler != null && handler.getLooper() != null) {
            mHandler = new GestureHandler(handler.getLooper());
        } else {
            mHandler = new GestureHandler();
        }
        mListener = listener;
        if (listener instanceof OnDoubleTapListener) {
            setOnDoubleTapListener((OnDoubleTapListener) listener);
        }
        init(context);
    }

    public GestureDetector(Context context, OnGestureListener listener,
                           Handler handler, boolean unused,
                           boolean ignoreMultitouch) {
        this(context, listener, handler, unused);
    }

    private void init(Context context) {
        int touchSlop = 24;
        int doubleTapSlop = 300;
        if (context != null) {
            try {
                ViewConfiguration vc = ViewConfiguration.get(context);
                touchSlop = vc.getScaledTouchSlop();
                doubleTapSlop = vc.getScaledDoubleTapSlop();
            } catch (Throwable ignored) {
                // Keep density-independent fallbacks if no display metrics yet.
            }
        }
        if (touchSlop < 1) touchSlop = 1;
        if (doubleTapSlop < 1) doubleTapSlop = 1;
        mTouchSlopSquare = touchSlop * touchSlop;
        mDoubleTapSlopSquare = doubleTapSlop * doubleTapSlop;
    }

    public void setOnDoubleTapListener(OnDoubleTapListener listener) {
        mDoubleTapListener = listener;
    }

    public void setLongpressEnabled(boolean enabled) {
        mLongpressEnabled = enabled;
    }

    public boolean isLongpressEnabled() {
        return mLongpressEnabled;
    }

    private void dispatchLongPress() {
        mHandler.removeMessages(TAP);
        mDeferConfirmSingleTap = false;
        mInLongPress = true;
        mListener.onLongPress(mCurrentDownEvent);
    }

    private boolean isConsideredDoubleTap(MotionEvent firstDown,
                                          MotionEvent previousUp,
                                          MotionEvent secondDown) {
        if (!mAlwaysInTapRegion) return false;
        long duration = secondDown.getEventTime() - previousUp.getEventTime();
        if (duration <= 0 || duration > ViewConfiguration.getDoubleTapTimeout()) {
            return false;
        }
        int deltaX = (int) firstDown.getX() - (int) secondDown.getX();
        int deltaY = (int) firstDown.getY() - (int) secondDown.getY();
        return deltaX * deltaX + deltaY * deltaY < mDoubleTapSlopSquare;
    }

    public boolean onTouchEvent(MotionEvent event) {
        if (event == null || mListener == null) return false;
        boolean handled = false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                boolean isDoubleTap = false;
                if (mDoubleTapListener != null) {
                    boolean hadTapMessage = mHandler.hasMessages(TAP);
                    if (hadTapMessage) mHandler.removeMessages(TAP);
                    if (mCurrentDownEvent != null && mPreviousUpEvent != null
                            && hadTapMessage
                            && isConsideredDoubleTap(mCurrentDownEvent,
                                    mPreviousUpEvent, event)) {
                        isDoubleTap = true;
                    }
                }
                mAlwaysInTapRegion = true;
                mInLongPress = false;
                mStillDown = true;
                mDeferConfirmSingleTap = false;
                mIsDoubleTapping = false;
                mHandler.removeMessages(SHOW_PRESS);
                mHandler.removeMessages(LONG_PRESS);
                mHandler.removeMessages(TAP);

                MotionEvent oldDown = mCurrentDownEvent;
                mCurrentDownEvent = MotionEvent.obtain(event);
                mLastFocusX = event.getX();
                mLastFocusY = event.getY();

                if (isDoubleTap && mDoubleTapListener != null) {
                    mIsDoubleTapping = true;
                    handled |= mDoubleTapListener.onDoubleTap(oldDown);
                    handled |= mDoubleTapListener.onDoubleTapEvent(event);
                } else {
                    handled |= mListener.onDown(event);
                    mHandler.sendEmptyMessageDelayed(SHOW_PRESS,
                            ViewConfiguration.getTapTimeout());
                    if (mLongpressEnabled) {
                        mHandler.sendEmptyMessageDelayed(LONG_PRESS,
                                ViewConfiguration.getLongPressTimeout());
                    }
                    if (mDoubleTapListener != null) {
                        mHandler.sendEmptyMessageDelayed(TAP,
                                ViewConfiguration.getDoubleTapTimeout());
                    }
                }
                if (oldDown != null) oldDown.recycle();
                return handled;
            }
            case MotionEvent.ACTION_MOVE: {
                if (mInLongPress) {
                    return true;
                }
                if (mIsDoubleTapping && mDoubleTapListener != null) {
                    return mDoubleTapListener.onDoubleTapEvent(event);
                }
                if (event.getPointerCount() > 1) {
                    // Multi-touch is not a single tap; leave scroll/fling to
                    // higher-level detectors such as ScaleGestureDetector.
                    mAlwaysInTapRegion = false;
                    mHandler.removeMessages(TAP);
                    mHandler.removeMessages(SHOW_PRESS);
                    mHandler.removeMessages(LONG_PRESS);
                    return true;
                }
                float x = event.getX();
                float y = event.getY();
                if (mAlwaysInTapRegion) {
                    int deltaX = (int) (x - mCurrentDownEvent.getX());
                    int deltaY = (int) (y - mCurrentDownEvent.getY());
                    if (deltaX * deltaX + deltaY * deltaY > mTouchSlopSquare) {
                        handled = mListener.onScroll(mCurrentDownEvent, event,
                                -deltaX, -deltaY);
                        mLastFocusX = x;
                        mLastFocusY = y;
                        mAlwaysInTapRegion = false;
                        mHandler.removeMessages(TAP);
                        mHandler.removeMessages(SHOW_PRESS);
                        mHandler.removeMessages(LONG_PRESS);
                    }
                } else {
                    float scrollX = mLastFocusX - x;
                    float scrollY = mLastFocusY - y;
                    if (scrollX != 0f || scrollY != 0f) {
                        mLastFocusX = x;
                        mLastFocusY = y;
                        handled = mListener.onScroll(mCurrentDownEvent, event,
                                scrollX, scrollY);
                    }
                }
                return handled;
            }
            case MotionEvent.ACTION_UP: {
                mStillDown = false;
                mHandler.removeMessages(SHOW_PRESS);
                mHandler.removeMessages(LONG_PRESS);
                if (mIsDoubleTapping) {
                    handled |= mDoubleTapListener.onDoubleTapEvent(event);
                    mIsDoubleTapping = false;
                    mHandler.removeMessages(TAP);
                } else if (mInLongPress) {
                    mInLongPress = false;
                    mHandler.removeMessages(TAP);
                } else if (mAlwaysInTapRegion) {
                    handled |= mListener.onSingleTapUp(event);
                    if (mDeferConfirmSingleTap && mDoubleTapListener != null) {
                        mDeferConfirmSingleTap = false;
                        mDoubleTapListener.onSingleTapConfirmed(event);
                    }
                } else {
                    mHandler.removeMessages(TAP);
                }
                if (mPreviousUpEvent != null) mPreviousUpEvent.recycle();
                mPreviousUpEvent = MotionEvent.obtain(event);
                return handled;
            }
            case MotionEvent.ACTION_CANCEL: {
                mHandler.removeMessages(SHOW_PRESS);
                mHandler.removeMessages(LONG_PRESS);
                mHandler.removeMessages(TAP);
                mStillDown = false;
                mIsDoubleTapping = false;
                mInLongPress = false;
                mAlwaysInTapRegion = false;
                mDeferConfirmSingleTap = false;
                return false;
            }
            default:
                return false;
        }
    }
}