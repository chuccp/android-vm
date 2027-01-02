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
    private int mFirstDayOfWeek;
    private int mShowWeekNumber;
    private int mShownWeekCount;
    private int mSelectedWeekBackgroundColor;
    private int mFocusedMonthDateColor;
    private int mUnfocusedMonthDateColor;
    private int mSelectedDateVerticalBarColor;
    private int mWeekDayTextColor;
    private int mDateTextColor;
    /**
     * 日期的"天"表示（mDate / 86400000）。场景协议里的控件状态只有 int32 槽
     * （kPropProgress），毫秒量级的时间戳塞不进去；按天折算后宿主乘回即可还原
     * 到当天零点，足够对齐日历控件的高亮日期与月份。
     */
    private int mDateDays;

    /**
     * AOSP CalendarView 固定外观高度为 320dp（受 EXACTLY/AT_MOST 约束收敛）；
     * 运行时没有内层 SimpleMonthView 子节点，不能落到 FrameLayout 的空 0 高。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final float density = getResources() == null ? 1f
                : getResources().getDisplayMetrics().density;
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        final int desiredWidth = (int) (350f * density);
        final int desiredHeight = (int) (320f * density + 0.5f);
        int width = widthMode == MeasureSpec.EXACTLY ? widthSize
                : (widthMode == MeasureSpec.AT_MOST
                        ? Math.min(desiredWidth, widthSize) : desiredWidth);
        int height = heightMode == MeasureSpec.EXACTLY ? heightSize
                : (heightMode == MeasureSpec.AT_MOST
                        ? Math.min(desiredHeight, heightSize) : desiredHeight);
        width = Math.max(width, getSuggestedMinimumWidth());
        height = Math.max(height, getSuggestedMinimumHeight());
        setMeasuredDimension(width, height);
    }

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

    /** Host calendar field feedback: year, zero-based month, day of month. */
    public void onHostFieldsChanged(int year, int monthOfYear, int dayOfMonth) {
        mDateDays = daysFromCivil(year, monthOfYear, dayOfMonth);
        mDate = (long) mDateDays * 86400000L;
        if (mOnDateChangeListener != null) {
            mOnDateChangeListener.onSelectedDayChange(
                    this, year, monthOfYear, dayOfMonth);
        }
        invalidate();
    }

    /** Gregorian days since 1970-01-01, matching mDateDays' UTC convention. */
    private static int daysFromCivil(int year, int monthIndex, int day) {
        int y = year;
        int m = monthIndex + 1;
        y -= m <= 2 ? 1 : 0;
        final int era = (y >= 0 ? y : y - 399) / 400;
        final int yoe = y - era * 400;
        final int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + day - 1;
        final int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468;
    }
}
