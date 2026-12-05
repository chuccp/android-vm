package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.View;

/** Paired zoom-in/zoom-out buttons with visibility and enabled-state controls. */
public class ZoomControls extends LinearLayout {
    private final ZoomButton mZoomIn;
    private final ZoomButton mZoomOut;

    public ZoomControls(Context context) { this(context, null); }
    public ZoomControls(Context context, AttributeSet attrs) {
        super(context, attrs);
        setOrientation(HORIZONTAL);
        setGravity(android.view.Gravity.CENTER);
        mZoomIn = new ZoomButton(context);
        mZoomOut = new ZoomButton(context);
        mZoomIn.setContentDescription("Zoom in");
        mZoomOut.setContentDescription("Zoom out");
        addView(mZoomOut);
        addView(mZoomIn);
    }

    public void setOnZoomInClickListener(View.OnClickListener listener) {
        mZoomIn.setOnClickListener(listener);
    }
    public void setOnZoomOutClickListener(View.OnClickListener listener) {
        mZoomOut.setOnClickListener(listener);
    }
    public void setZoomSpeed(long speed) {
        mZoomIn.setZoomSpeed(speed);
        mZoomOut.setZoomSpeed(speed);
    }
    public void setIsZoomInEnabled(boolean enabled) { mZoomIn.setEnabled(enabled); }
    public void setIsZoomOutEnabled(boolean enabled) { mZoomOut.setEnabled(enabled); }
    public void show() { setVisibility(VISIBLE); }
    public void hide() { setVisibility(GONE); }
    @Override public boolean hasFocus() { return mZoomIn.hasFocus() || mZoomOut.hasFocus(); }
    @Override public boolean onTouchEvent(MotionEvent event) { return true; }
    @Override public CharSequence getAccessibilityClassName() { return ZoomControls.class.getName(); }
}
