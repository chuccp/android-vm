package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.TimePicker（lib owner）。
 *
 * <p>状态面 + OnTimeChangedListener。
 */
public class TimePicker extends FrameLayout {

    public TimePicker(Context context) {
        super(context);
    }

    public TimePicker(Context context, android.util.AttributeSet attrs) {
        super(context, attrs);
    }

    public TimePicker(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public TimePicker(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public interface OnTimeChangedListener {
        void onTimeChanged(TimePicker view, int hourOfDay, int minute);
    }

    private OnTimeChangedListener mOnTimeChangedListener;
    private int mHour;
    private int mMinute;

    public void setOnTimeChangedListener(OnTimeChangedListener listener) {
        mOnTimeChangedListener = listener;
    }

    public void setHour(int hour) {
        mHour = hour;
    }

    public void setMinute(int minute) {
        mMinute = minute;
    }

    public int getHour() {
        return mHour;
    }

    public int getMinute() {
        return mMinute;
    }

    public void setIs24HourView(Boolean is24HourView) {
    }

    /** Host picker field feedback: hour of day and minute. */
    public void onHostFieldsChanged(int hourOfDay, int minute, int ignored) {
        mHour = hourOfDay;
        mMinute = minute;
        if (mOnTimeChangedListener != null) {
            mOnTimeChangedListener.onTimeChanged(this, mHour, mMinute);
        }
        invalidate();
    }
}
