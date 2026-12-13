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
    /**
     * 日期的"天"表示（mDate / 86400000）。场景协议里的控件状态只有 int32 槽
     * （kPropProgress），毫秒量级的时间戳塞不进去；按天折算后宿主乘回即可还原
     * 到当天零点，足够对齐日历控件的高亮日期与月份。
     */
    private int mDateDays;

    public void setOnDateChangeListener(OnDateChangeListener listener) {
        mOnDateChangeListener = listener;
    }

    public long getDate() {
        return mDate;
    }

    public void setDate(long date) {
        mDate = date;
        mDateDays = (int) (date / 86400000L);
    }

    public void setDate(long date, boolean animate, boolean center) {
        mDate = date;
        mDateDays = (int) (date / 86400000L);
    }
}
