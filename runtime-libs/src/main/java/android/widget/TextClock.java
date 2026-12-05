package android.widget;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.AttributeSet;

import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.TimeZone;

/** Guest TextClock with live formatting and timezone semantics. */
public class TextClock extends TextView {
    public static final CharSequence DEFAULT_FORMAT_12_HOUR = "h:mm aa";
    public static final CharSequence DEFAULT_FORMAT_24_HOUR = "H:mm";

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable ticker = new Runnable() {
        @Override
        public void run() {
            refreshTime();
            if (attached) {
                handler.postDelayed(this, getUpdatePeriod());
            }
        }
    };

    private CharSequence format12Hour = DEFAULT_FORMAT_12_HOUR;
    private CharSequence format24Hour = DEFAULT_FORMAT_24_HOUR;
    private String timeZone = TimeZone.getDefault().getID();
    private boolean attached;

    public TextClock(Context context) {
        super(context);
        refreshTime();
    }

    public TextClock(Context context, AttributeSet attrs) {
        super(context, attrs);
        refreshTime();
    }

    public TextClock(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        refreshTime();
    }

    public TextClock(Context context, AttributeSet attrs, int defStyleAttr,
                     int defStyleRes) {
        super(context, attrs, defStyleAttr);
        refreshTime();
    }

    public CharSequence getFormat12Hour() {
        return format12Hour;
    }

    public CharSequence getFormat24Hour() {
        return format24Hour;
    }

    public String getTimeZone() {
        return timeZone;
    }

    public boolean is24HourModeEnabled() {
        return format24Hour != null;
    }

    public void setFormat12Hour(CharSequence value) {
        format12Hour = value == null ? DEFAULT_FORMAT_12_HOUR : value;
        refreshAndReschedule();
    }

    public void setFormat24Hour(CharSequence value) {
        format24Hour = value == null ? DEFAULT_FORMAT_24_HOUR : value;
        refreshAndReschedule();
    }

    public void setTimeZone(String value) {
        timeZone = value == null || value.isEmpty()
                ? TimeZone.getDefault().getID() : value;
        refreshAndReschedule();
    }

    public void refreshTime() {
        CharSequence pattern = is24HourModeEnabled() ? format24Hour : format12Hour;
        SimpleDateFormat formatter = new SimpleDateFormat(
                pattern.toString(), Locale.getDefault());
        formatter.setTimeZone(TimeZone.getTimeZone(timeZone));
        setText(formatter.format(new Date()));
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        attached = true;
        refreshAndReschedule();
    }

    @Override
    protected void onDetachedFromWindow() {
        attached = false;
        handler.removeCallbacks(ticker);
        super.onDetachedFromWindow();
    }

    private void refreshAndReschedule() {
        handler.removeCallbacks(ticker);
        refreshTime();
        if (attached) handler.postDelayed(ticker, getUpdatePeriod());
    }

    private long getUpdatePeriod() {
        CharSequence pattern = is24HourModeEnabled() ? format24Hour : format12Hour;
        String value = pattern == null ? "" : pattern.toString();
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (c == '\'') {
                int end = value.indexOf('\'', i + 1);
                if (end < 0) break;
                i = end;
            } else if (c == 's' || c == 'S') {
                return 1000L;
            }
        }
        return 60_000L;
    }
}
