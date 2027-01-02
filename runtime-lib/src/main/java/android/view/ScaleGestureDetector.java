package android.view;

import android.content.Context;

/** Minimum Guest scale-gesture surface. */
public class ScaleGestureDetector {
    public interface OnScaleGestureListener {
        boolean onScale(ScaleGestureDetector detector);
        boolean onScaleBegin(ScaleGestureDetector detector);
        void onScaleEnd(ScaleGestureDetector detector);
    }

    public static class SimpleOnScaleGestureListener
            implements OnScaleGestureListener {
        public boolean onScale(ScaleGestureDetector detector) { return false; }
        public boolean onScaleBegin(ScaleGestureDetector detector) {
            return true;
        }
        public void onScaleEnd(ScaleGestureDetector detector) { }
    }

    private final OnScaleGestureListener mListener;

    public ScaleGestureDetector(Context context,
                                OnScaleGestureListener listener) {
        this(context, listener, null);
    }

    public ScaleGestureDetector(Context context,
                                OnScaleGestureListener listener,
                                android.os.Handler handler) {
        mListener = listener;
    }

    public boolean onTouchEvent(MotionEvent event) {
        return false;
    }

    public boolean isInProgress() {
        return false;
    }

    public float getScaleFactor() {
        return 1f;
    }

    public float getFocusX() {
        return 0f;
    }

    public float getFocusY() {
        return 0f;
    }

    public long getEventTime() {
        return 0L;
    }

    public void setQuickScaleEnabled(boolean enabled) {
    }

    public boolean isQuickScaleEnabled() {
        return false;
    }
}
