package android.view;

import android.content.Context;
import android.os.Handler;

/** Guest-owned gesture recognizer for single-tap semantics. */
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

    private final OnGestureListener mListener;
    private OnDoubleTapListener mDoubleTapListener;
    private boolean mLongpressEnabled = true;
    private boolean mDown;

    @Deprecated
    public GestureDetector(OnGestureListener listener) {
        this(null, listener, null);
    }

    @Deprecated
    public GestureDetector(OnGestureListener listener, Handler handler) {
        this(null, listener, handler);
    }

    public GestureDetector(Context context, OnGestureListener listener) {
        mListener = listener;
    }

    public GestureDetector(Context context, OnGestureListener listener,
                           Handler handler) {
        this(context, listener);
    }

    public GestureDetector(Context context, OnGestureListener listener,
                           Handler handler, boolean unused) {
        this(context, listener);
    }

    public GestureDetector(Context context, OnGestureListener listener,
                           Handler handler, boolean unused,
                           boolean ignoreMultitouch) {
        this(context, listener);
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

    public boolean onTouchEvent(MotionEvent event) {
        if (event == null || mListener == null) return false;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                mDown = mListener.onDown(event);
                return mDown;
            case MotionEvent.ACTION_UP:
                if (!mDown) return false;
                mDown = false;
                boolean tapped = mListener.onSingleTapUp(event);
                if (mDoubleTapListener != null) {
                    tapped |= mDoubleTapListener.onSingleTapConfirmed(event);
                }
                return tapped;
            case MotionEvent.ACTION_CANCEL:
                mDown = false;
                return false;
            default:
                return false;
        }
    }
}
