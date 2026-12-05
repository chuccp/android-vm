package android.widget;

import android.content.Context;
import android.os.SystemClock;
import android.util.AttributeSet;

import java.text.SimpleDateFormat;
import java.util.Date;

/** Self-updating HH:mm digital clock. */
public class DigitalClock extends TextView {
    private final SimpleDateFormat formatter = new SimpleDateFormat("HH:mm");
    private final Runnable tick = new Runnable() {
        @Override public void run() {
            setText(formatter.format(new Date()));
            postDelayed(this, delayToNextMinute());
        }
    };

    public DigitalClock(Context context) { this(context, null); }
    public DigitalClock(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        tick.run();
    }

    @Override protected void onDetachedFromWindow() {
        removeCallbacks(tick);
        super.onDetachedFromWindow();
    }

    @Override public CharSequence getAccessibilityClassName() {
        return DigitalClock.class.getName();
    }

    private static long delayToNextMinute() {
        long now = System.currentTimeMillis();
        return Math.max(1L, 60000L - now % 60000L);
    }
}
