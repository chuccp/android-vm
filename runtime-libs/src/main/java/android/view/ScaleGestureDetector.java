package android.view;

import android.content.Context;

/** Multi-pointer scale state with focus and span tracking. */
public class ScaleGestureDetector {
    public interface OnScaleGestureListener {
        boolean onScaleBegin(ScaleGestureDetector detector);
        boolean onScale(ScaleGestureDetector detector);
        void onScaleEnd(ScaleGestureDetector detector);
    }

    public static class SimpleOnScaleGestureListener implements OnScaleGestureListener {
        @Override public boolean onScaleBegin(ScaleGestureDetector detector) { return true; }
        @Override public boolean onScale(ScaleGestureDetector detector) { return false; }
        @Override public void onScaleEnd(ScaleGestureDetector detector) { }
    }

    private final OnScaleGestureListener listener;
    private int minSpan;
    private float focusX;
    private float focusY;
    private float currSpan;
    private float prevSpan;
    private float initialSpan;
    private float currTime;
    private float prevTime;
    private long currTimeDelta;
    private boolean inProgress;
    private boolean quickScaleEnabled;
    private boolean stylusScaleEnabled;

    public ScaleGestureDetector(Context context, OnScaleGestureListener listener) {
        if (listener == null) throw new NullPointerException("listener");
        this.listener = listener;
        float density = context == null ? 1f
                : context.getResources().getDisplayMetrics().density;
        minSpan = Math.max(1, Math.round(density * 4f));
    }

    public boolean onTouchEvent(MotionEvent event) {
        int count = event.getPointerCount();
        int action = event.getActionMasked();
        if (count < 2) {
            if (inProgress) {
                inProgress = false;
                listener.onScaleEnd(this);
            }
            return false;
        }
        float fx = 0f;
        float fy = 0f;
        for (int i = 0; i < count; i++) {
            fx += event.getX(i);
            fy += event.getY(i);
        }
        focusX = fx / count;
        focusY = fy / count;
        float span = 0f;
        for (int i = 0; i < count; i++) {
            span += (float) Math.hypot(event.getX(i) - focusX, event.getY(i) - focusY);
        }
        span /= count;
        prevSpan = currSpan;
        prevTime = currTime;
        currSpan = span;
        currTime = event.getEventTime();
        currTimeDelta = (long) Math.max(0f, currTime - prevTime);

        boolean configChanged = action == MotionEvent.ACTION_POINTER_DOWN
                || action == MotionEvent.ACTION_POINTER_UP;
        if (!inProgress && currSpan >= minSpan && configChanged) {
            initialSpan = currSpan;
            inProgress = listener.onScaleBegin(this);
            return true;
        }
        if (inProgress && (action == MotionEvent.ACTION_MOVE || configChanged)) {
            return listener.onScale(this);
        }
        if (inProgress && action == MotionEvent.ACTION_UP) {
            inProgress = false;
            listener.onScaleEnd(this);
        }
        return inProgress;
    }

    public void setQuickScaleEnabled(boolean enabled) { quickScaleEnabled = enabled; }
    public boolean isQuickScaleEnabled() { return quickScaleEnabled; }
    public void setStylusScaleEnabled(boolean enabled) { stylusScaleEnabled = enabled; }
    public boolean isStylusScaleEnabled() { return stylusScaleEnabled; }
    public boolean isInProgress() { return inProgress; }
    public float getFocusX() { return focusX; }
    public float getFocusY() { return focusY; }
    public float getCurrentSpan() { return currSpan; }
    public float getCurrentSpanX() { return currSpan; }
    public float getCurrentSpanY() { return currSpan; }
    public float getPreviousSpan() { return prevSpan; }
    public float getPreviousSpanX() { return prevSpan; }
    public float getPreviousSpanY() { return prevSpan; }
    public float getScaleFactor() {
        return prevSpan > 0f ? currSpan / prevSpan : 1f;
    }
    public long getTimeDelta() { return currTimeDelta; }
    public long getEventTime() { return (long) currTime; }
}
