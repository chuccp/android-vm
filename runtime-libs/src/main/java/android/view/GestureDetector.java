package android.view;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

/** AOSP-compatible gesture state machine for taps, flings, scrolls and long presses. */
public class GestureDetector {
    public interface OnGestureListener {
        boolean onDown(MotionEvent e);
        void onShowPress(MotionEvent e);
        boolean onSingleTapUp(MotionEvent e);
        boolean onScroll(MotionEvent e1, MotionEvent e2, float distanceX, float distanceY);
        void onLongPress(MotionEvent e);
        boolean onFling(MotionEvent e1, MotionEvent e2, float velocityX, float velocityY);
    }

    public interface OnDoubleTapListener {
        boolean onSingleTapConfirmed(MotionEvent e);
        boolean onDoubleTap(MotionEvent e);
        boolean onDoubleTapEvent(MotionEvent e);
    }

    public interface OnContextClickListener {
        boolean onContextClick(MotionEvent e);
    }

    public static class SimpleOnGestureListener
            implements OnGestureListener, OnDoubleTapListener, OnContextClickListener {
        @Override public boolean onDown(MotionEvent e) { return false; }
        @Override public void onShowPress(MotionEvent e) { }
        @Override public boolean onSingleTapUp(MotionEvent e) { return false; }
        @Override public boolean onScroll(MotionEvent e1, MotionEvent e2,
                                         float distanceX, float distanceY) { return false; }
        @Override public void onLongPress(MotionEvent e) { }
        @Override public boolean onFling(MotionEvent e1, MotionEvent e2,
                                         float velocityX, float velocityY) { return false; }
        @Override public boolean onSingleTapConfirmed(MotionEvent e) { return false; }
        @Override public boolean onDoubleTap(MotionEvent e) { return false; }
        @Override public boolean onDoubleTapEvent(MotionEvent e) { return false; }
        @Override public boolean onContextClick(MotionEvent e) { return false; }
    }

    private static final long LONG_PRESS_TIMEOUT = 500L;
    private static final long TAP_TIMEOUT = 100L;
    private static final long DOUBLE_TAP_TIMEOUT = 300L;
    private static final int TAP = 1;
    private static final int SHOW_PRESS = 2;
    private static final int LONG_PRESS = 3;
    private static final int DOUBLE_TAP = 4;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final OnGestureListener listener;
    private OnDoubleTapListener doubleTapListener;
    private OnContextClickListener contextClickListener;

    private MotionEvent previousDown;
    private float downX;
    private float downY;
    private float lastX;
    private float lastY;
    private long downTime;
    private int tapCount;
    private boolean inLongPress;
    private boolean alwaysInTapRegion;
    private boolean alwaysInBiggerTapRegion;
    private boolean isDoubleTapping;
    private boolean deferConfirmSingleTap;
    private boolean longpressEnabled = true;
    private int touchSlop;
    private int doubleTapSlop;

    private final Runnable showPress = new Runnable() {
        @Override public void run() {
            if (!inLongPress) {
                listener.onShowPress(makeEvent(previousDown, MotionEvent.ACTION_DOWN,
                        lastX, lastY));
            }
        }
    };

    private final Runnable longPress = new Runnable() {
        @Override public void run() {
            if (listener != null) {
                inLongPress = true;
                listener.onLongPress(makeEvent(previousDown, MotionEvent.ACTION_DOWN,
                        lastX, lastY));
            }
        }
    };

    private final Runnable confirmTap = new Runnable() {
        @Override public void run() {
            if (doubleTapListener != null && !deferConfirmSingleTap) {
                doubleTapListener.onSingleTapConfirmed(makeEvent(previousDown,
                        MotionEvent.ACTION_UP, lastX, lastY));
            }
        }
    };

    private final Runnable finishDoubleTap = new Runnable() {
        @Override public void run() {
            tapCount = 0;
            isDoubleTapping = false;
        }
    };

    public GestureDetector(Context context, OnGestureListener listener) {
        this(context, listener, null);
    }

    public GestureDetector(Context context, OnGestureListener listener, Handler handler) {
        if (listener == null) throw new NullPointerException("OnGestureListener must not be null");
        this.listener = listener;
        if (listener instanceof OnDoubleTapListener) {
            doubleTapListener = (OnDoubleTapListener) listener;
        }
        if (listener instanceof OnContextClickListener) {
            contextClickListener = (OnContextClickListener) listener;
        }
        float density = context == null ? 1f
                : context.getResources().getDisplayMetrics().density;
        touchSlop = Math.max(1, Math.round(density * 8f));
        doubleTapSlop = Math.max(touchSlop, Math.round(density * 100f));
    }

    @Deprecated
    public GestureDetector(OnGestureListener listener) {
        this(null, listener);
    }

    @Deprecated
    public GestureDetector(OnGestureListener listener, Handler handler) {
        this(null, listener, handler);
    }

    public void setOnDoubleTapListener(OnDoubleTapListener listener) {
        doubleTapListener = listener;
    }

    public void setContextClickListener(OnContextClickListener listener) {
        contextClickListener = listener;
    }

    public void setOnContextClickListener(OnContextClickListener listener) {
        contextClickListener = listener;
    }

    public void setIsLongpressEnabled(boolean enabled) {
        if (!enabled) handler.removeCallbacks(longPress);
        longpressEnabled = enabled;
    }

    public boolean isLongpressEnabled() {
        return longpressEnabled;
    }

    public boolean onTouchEvent(MotionEvent ev) {
        if (ev == null) throw new NullPointerException("event must not be null");
        int action = ev.getActionMasked();
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
            cancelTimers();
        }
        if (action == MotionEvent.ACTION_DOWN) {
            handler.removeCallbacks(confirmTap);
            handler.removeCallbacks(finishDoubleTap);
            if (tapCount > 0) {
                float dx = Math.abs(ev.getX() - downX);
                float dy = Math.abs(ev.getY() - downY);
                if (dx <= doubleTapSlop && dy <= doubleTapSlop
                        && ev.getEventTime() - downTime <= DOUBLE_TAP_TIMEOUT) {
                    tapCount = 0;
                    isDoubleTapping = true;
                    deferConfirmSingleTap = true;
                    if (doubleTapListener != null) {
                        doubleTapListener.onDoubleTap(ev);
                        return true;
                    }
                }
            }
            tapCount = 1;
            downTime = ev.getEventTime();
            downX = lastX = ev.getX();
            downY = lastY = ev.getY();
            alwaysInTapRegion = true;
            alwaysInBiggerTapRegion = true;
            inLongPress = false;
            previousDown = MotionEvent.obtain(ev);
            listener.onDown(ev);
            handler.postDelayed(showPress, TAP_TIMEOUT);
            if (longpressEnabled) handler.postDelayed(longPress, LONG_PRESS_TIMEOUT);
            return true;
        }

        if (action == MotionEvent.ACTION_POINTER_DOWN) {
            alwaysInTapRegion = false;
            alwaysInBiggerTapRegion = false;
            handler.removeCallbacks(showPress);
            handler.removeCallbacks(longPress);
            return true;
        }

        if (action == MotionEvent.ACTION_MOVE) {
            lastX = ev.getX();
            lastY = ev.getY();
            if (isDoubleTapping && doubleTapListener != null) {
                return doubleTapListener.onDoubleTapEvent(ev);
            }
            float dx = ev.getX() - downX;
            float dy = ev.getY() - downY;
            if (alwaysInTapRegion) {
                float distance = (float) Math.hypot(dx, dy);
                if (distance > touchSlop) {
                    alwaysInTapRegion = false;
                    handler.removeCallbacks(showPress);
                }
            }
            if (previousDown != null) {
                listener.onScroll(previousDown, ev, -(ev.getX() - lastX),
                        -(ev.getY() - lastY));
            }
            return true;
        }

        if (action == MotionEvent.ACTION_UP) {
            lastX = ev.getX();
            lastY = ev.getY();
            if (isDoubleTapping && doubleTapListener != null) {
                boolean handled = doubleTapListener.onDoubleTapEvent(ev);
                deferConfirmSingleTap = false;
                handler.postDelayed(finishDoubleTap, DOUBLE_TAP_TIMEOUT);
                return handled;
            }
            if (!inLongPress) listener.onSingleTapUp(ev);
            if (doubleTapListener != null && !isDoubleTapping) {
                handler.postDelayed(confirmTap, DOUBLE_TAP_TIMEOUT);
            }
            tapCount = 0;
            return true;
        }

        if (action == MotionEvent.ACTION_CANCEL) {
            tapCount = 0;
            isDoubleTapping = false;
        }
        return false;
    }

    private void cancelTimers() {
        handler.removeCallbacks(showPress);
        handler.removeCallbacks(longPress);
    }

    private MotionEvent makeEvent(MotionEvent source, int action, float x, float y) {
        long down = source == null ? SystemClock.uptimeMillis() : source.getDownTime();
        return MotionEvent.obtain(down, SystemClock.uptimeMillis(), action, x, y,
                1f, 1f, 0, 1f, 1f, -1, 0);
    }
}
