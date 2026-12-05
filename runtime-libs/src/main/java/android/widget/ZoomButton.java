package android.widget;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

/** Auto-repeating image button used by zoom controls. */
public class ZoomButton extends ImageButton implements View.OnLongClickListener {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private long zoomSpeed = 100L;
    private boolean repeating;

    private final Runnable repeat = new Runnable() {
        @Override public void run() {
            if (!repeating || !isEnabled()) return;
            performClick();
            handler.postDelayed(this, zoomSpeed);
        }
    };

    public ZoomButton(Context context) { this(context, null); }
    public ZoomButton(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public ZoomButton(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }
    public ZoomButton(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr);
        setOnLongClickListener(this);
    }

    public void setZoomSpeed(long speed) { zoomSpeed = Math.max(16L, speed); }
    @Override public boolean onLongClick(View v) {
        repeating = true;
        handler.postDelayed(repeat, zoomSpeed);
        return true;
    }
    @Override public boolean onTouchEvent(MotionEvent event) {
        boolean handled = super.onTouchEvent(event);
        if (event.getActionMasked() == MotionEvent.ACTION_UP
                || event.getActionMasked() == MotionEvent.ACTION_CANCEL) {
            repeating = false;
            handler.removeCallbacks(repeat);
        }
        return handled;
    }
    @Override public boolean onKeyUp(int keyCode, KeyEvent event) {
        repeating = false;
        handler.removeCallbacks(repeat);
        return super.onKeyUp(keyCode, event);
    }
    @Override public void setEnabled(boolean enabled) {
        super.setEnabled(enabled);
        if (!enabled) {
            repeating = false;
            handler.removeCallbacks(repeat);
        }
    }
    public boolean dispatchUnhandledMove(View focused, int direction) {
        return false;
    }
    @Override public CharSequence getAccessibilityClassName() { return ZoomButton.class.getName(); }
}
