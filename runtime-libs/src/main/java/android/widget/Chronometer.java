package android.widget;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.AttributeSet;

/** Guest Chronometer using monotonic elapsed time. */
public class Chronometer extends TextView {
    public interface OnChronometerTickListener {
        void onChronometerTick(Chronometer chronometer);
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable ticker = new Runnable() {
        @Override
        public void run() {
            updateText();
            if (running) {
                handler.postDelayed(this, 1000L);
            }
        }
    };

    private long base;
    private boolean running;
    private boolean countDown;
    private String format;
    private OnChronometerTickListener listener;

    public Chronometer(Context context) {
        super(context);
    }

    public Chronometer(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public Chronometer(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public Chronometer(Context context, AttributeSet attrs, int defStyleAttr,
                       int defStyleRes) {
        super(context, attrs, defStyleAttr);
    }

    public long getBase() {
        return base;
    }

    public String getFormat() {
        return format;
    }

    public OnChronometerTickListener getOnChronometerTickListener() {
        return listener;
    }

    public boolean isCountDown() {
        return countDown;
    }

    public boolean isTheFinalCountDown() {
        return countDown && running && SystemClock.elapsedRealtime() >= base;
    }

    public void setBase(long value) {
        base = value;
        updateText();
    }

    public void setCountDown(boolean value) {
        countDown = value;
        updateText();
    }

    public void setFormat(String value) {
        format = value;
        updateText();
    }

    public void setOnChronometerTickListener(OnChronometerTickListener value) {
        listener = value;
    }

    public void start() {
        if (base == 0L) {
            base = SystemClock.elapsedRealtime();
        }
        running = true;
        handler.removeCallbacks(ticker);
        ticker.run();
    }

    public void stop() {
        running = false;
        handler.removeCallbacks(ticker);
    }

    private void updateText() {
        long now = SystemClock.elapsedRealtime();
        long elapsed = (countDown ? base - now : now - base) / 1000L;
        long seconds = Math.abs(elapsed);
        long hours = seconds / 3600L;
        long minutes = (seconds / 60L) % 60L;
        long secs = seconds % 60L;
        String value = hours > 0
                ? String.format("%d:%02d:%02d", hours, minutes, secs)
                : String.format("%02d:%02d", minutes, secs);
        if (elapsed < 0) value = "-" + value;
        setText(format == null ? value : String.format(format, value));
        if (listener != null) listener.onChronometerTick(this);
    }

    @Override
    protected void onDetachedFromWindow() {
        stop();
        super.onDetachedFromWindow();
    }
}
