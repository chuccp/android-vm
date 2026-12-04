package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/** CalendarView date surface; host uses the real calendar widget. */
public class CalendarView extends FrameLayout {
    private long mDate;
    private int mYear = 1970;
    private int mMonth = 1;
    private int mDay = 1;

    public CalendarView(Context context) {
        super(context);
    }

    public CalendarView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public CalendarView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public void setDate(long millis) {
        mDate = millis;
        java.util.Calendar calendar = java.util.Calendar.getInstance();
        calendar.setTimeInMillis(millis);
        mYear = calendar.get(java.util.Calendar.YEAR);
        mMonth = calendar.get(java.util.Calendar.MONTH) + 1;
        mDay = calendar.get(java.util.Calendar.DAY_OF_MONTH);
    }

    public void setDate(long millis, boolean animate, boolean center) {
        setDate(millis);
    }

    public long getDate() {
        return mDate;
    }

    public void setShownWeekCount(int count) {
    }

    public void setShowWeekNumber(boolean show) {
    }

    public void setDateFields(int year, int month, int day) {
        mYear = year;
        mMonth = month;
        mDay = day;
    }
}
