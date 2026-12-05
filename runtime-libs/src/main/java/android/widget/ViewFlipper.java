package android.widget;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.AttributeSet;

/** Guest ViewFlipper with interval and auto-start semantics. */
public class ViewFlipper extends ViewAnimator {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable flipper = new Runnable() {
        @Override
        public void run() {
            showNext();
            if (flipping) {
                handler.postDelayed(this, flipInterval);
            }
        }
    };

    private int flipInterval = 3000;
    private boolean autoStart;
    private boolean flipping;

    public ViewFlipper(Context context) {
        super(context);
    }

    public ViewFlipper(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public int getFlipInterval() {
        return flipInterval;
    }

    public boolean isAutoStart() {
        return autoStart;
    }

    public boolean isFlipping() {
        return flipping;
    }

    public void setAutoStart(boolean value) {
        autoStart = value;
    }

    public void setFlipInterval(int value) {
        flipInterval = Math.max(1, value);
        if (flipping) startFlipping();
    }

    public void startFlipping() {
        flipping = true;
        handler.removeCallbacks(flipper);
        handler.postDelayed(flipper, flipInterval);
    }

    public void stopFlipping() {
        flipping = false;
        handler.removeCallbacks(flipper);
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        if (autoStart) startFlipping();
    }

    @Override
    protected void onDetachedFromWindow() {
        stopFlipping();
        super.onDetachedFromWindow();
    }
}
