package android.widget;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.AttributeSet;

/** Adapter-backed flipper with timed advancement. */
public class AdapterViewFlipper extends AdapterViewAnimator {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable flipper = new Runnable() {
        @Override
        public void run() {
            showNext();
            if (flipping) handler.postDelayed(this, flipInterval);
        }
    };

    private int flipInterval = 3000;
    private boolean autoStart;
    private boolean flipping;

    public AdapterViewFlipper(Context context) {
        super(context);
    }

    public AdapterViewFlipper(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public AdapterViewFlipper(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public int getFlipInterval() {
        return flipInterval;
    }

    public void setFlipInterval(int flipInterval) {
        this.flipInterval = Math.max(1, flipInterval);
        if (flipping) startFlipping();
    }

    public boolean isAutoStart() {
        return autoStart;
    }

    public void setAutoStart(boolean autoStart) {
        this.autoStart = autoStart;
    }

    public boolean isFlipping() {
        return flipping;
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
