package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.CalendarView（lib owner）。
 *
 * <p>状态面 + OnDateChangeListener。
 */
public class CalendarView extends FrameLayout {

    public CalendarView(Context context) {
        super(context);
    }

    public CalendarView(Context context, android.util.AttributeSet attrs) {
        super(context, attrs);
    }

    public CalendarView(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public CalendarView(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public interface OnDateChangeListener {
        void onSelectedDayChange(CalendarView view, int year, int month, int dayOfMonth);
    }

    private OnDateChangeListener mOnDateChangeListener;
    private long mDate;

    public void setOnDateChangeListener(OnDateChangeListener listener) {
        mOnDateChangeListener = listener;
    }

    public long getDate() {
        return mDate;
    }

    public void setDate(long date) {
        mDate = date;
    }

    public void setDate(long date, boolean animate, boolean center) {
        mDate = date;
    }
}
