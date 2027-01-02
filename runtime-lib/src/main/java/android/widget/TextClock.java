package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.TextClock（lib owner）。
 *
 * <p>测量/布局复用 {@link TextView}，文本按 AOSP TextClock 语义使用当前时间、
 * 12/24 小时制与可选 format12/24Hour 模式格式化。
 */
public class TextClock extends TextView {

    public TextClock(Context context) {
        super(context);
    }

    public TextClock(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public TextClock(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public TextClock(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private CharSequence mFormat24Hour;
    private CharSequence mFormat12Hour;
    private String mTimeZone;
    private boolean mTimeFilled;

    public void setFormat24Hour(CharSequence format) {
        mFormat24Hour = format;
        mTimeFilled = false;
    }

    public CharSequence getFormat24Hour() {
        return mFormat24Hour;
    }

    public void setFormat12Hour(CharSequence format) {
        mFormat12Hour = format;
        mTimeFilled = false;
    }

    public CharSequence getFormat12Hour() {
        return mFormat12Hour;
    }

    public void setTimeZone(String timeZone) {
        mTimeZone = timeZone;
        mTimeFilled = false;
    }

    public String getTimeZone() {
        return mTimeZone;
    }

    public boolean is24HourModeEnabled() {
        Context context = getContext();
        if (context != null) {
            try {
                String setting = android.provider.Settings.System.getString(
                        context.getContentResolver(), "time_12_24");
                if ("24".equals(setting)) return true;
                if ("12".equals(setting)) return false;
                return android.text.format.DateFormat.is24HourFormat(context);
            } catch (Throwable ignored) {
            }
        }
        return false;
    }

    public void set24HourModeEnabled(boolean show24HourMode) {
        mTimeFilled = false;
    }

    public void setShowCurrentTime(boolean showTime) {
        mTimeFilled = false;
    }

    /** 按当前时间刷新文本（AOSP TextClock 默认 12/24 小时格式）。 */
    public void refreshTime() {
        boolean is24 = is24HourModeEnabled();
        CharSequence fmt = is24 ? mFormat24Hour : mFormat12Hour;
        String pattern = fmt != null && fmt.length() > 0 ? fmt.toString()
                : (is24 ? "HH:mm" : "h:mm\u202fa");
        java.text.SimpleDateFormat format;
        try {
            format = new java.text.SimpleDateFormat(pattern, java.util.Locale.US);
        } catch (IllegalArgumentException e) {
            format = new java.text.SimpleDateFormat(is24 ? "HH:mm" : "h:mm\u202fa",
                    java.util.Locale.US);
        }
        if (mTimeZone != null) {
            format.setTimeZone(java.util.TimeZone.getTimeZone(mTimeZone));
        }
        setText(format.format(new java.util.Date()));
        mTimeFilled = true;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        if (!mTimeFilled && (getText() == null || getText().length() == 0)) {
            refreshTime();
        }
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
    }

    @Override
    public void onAttachedToWindow() {
        super.onAttachedToWindow();
        if (!mTimeFilled) refreshTime();
    }
}
