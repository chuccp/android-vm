package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.DatePicker（lib owner）。
 *
 * <p>状态面 + OnDateChangedListener（直跑线 lambda 实现它）。
 */
public class DatePicker extends FrameLayout {

    public DatePicker(Context context) {
        super(context);
    }

    public DatePicker(Context context, android.util.AttributeSet attrs) {
        super(context, attrs);
    }

    public DatePicker(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public DatePicker(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public interface OnDateChangedListener {
        void onDateChanged(DatePicker view, int year, int monthOfYear, int dayOfMonth);
    }

    private OnDateChangedListener mOnDateChangedListener;
    private int mYear;
    private int mMonth;
    private int mDay;

    public void init(int year, int monthOfYear, int dayOfMonth,
                     OnDateChangedListener onDateChangedListener) {
        mYear = year;
        mMonth = monthOfYear;
        mDay = dayOfMonth;
        mOnDateChangedListener = onDateChangedListener;
    }

    public void updateDate(int year, int month, int dayOfMonth) {
        mYear = year;
        mMonth = month;
        mDay = dayOfMonth;
    }

    public int getYear() {
        return mYear;
    }

    public int getMonth() {
        return mMonth;
    }

    public int getDayOfMonth() {
        return mDay;
    }

    /** Host picker field feedback: year, zero-based month, day of month. */
    public void onHostFieldsChanged(int year, int monthOfYear, int dayOfMonth) {
        mYear = year;
        mMonth = monthOfYear;
        mDay = dayOfMonth;
        if (mOnDateChangedListener != null) {
            mOnDateChangedListener.onDateChanged(this, mYear, mMonth, mDay);
        }
        invalidate();
    }
}
