package android.widget;

import android.content.Context;
import android.content.res.TypedArray;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.DatePicker（lib owner）。
 *
 * <p>状态面 + OnDateChangedListener（直跑线 lambda 实现它）。
 * 真正绘制由宿主 RangeAdapter 的原生 DatePicker 完成；本类负责公开状态、
 * 展示模式与 wrap_content 测量口径，使宿主拿到的节点尺寸与直装一致。
 */
public class DatePicker extends FrameLayout {

    public static final int MODE_SPINNER = 1;
    public static final int MODE_CALENDAR = 2;

    private static final int ATTR_DATE_PICKER_MODE = 0x010104b3;

    private final int mDatePickerMode;

    public DatePicker(Context context) {
        this(context, null);
    }

    public DatePicker(Context context, android.util.AttributeSet attrs) {
        this(context, attrs, 0x0101035c);
    }

    public DatePicker(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }

    public DatePicker(Context context, android.util.AttributeSet attrs,
                      int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        int mode = MODE_CALENDAR;
        if (attrs != null) {
            TypedArray a = context.obtainStyledAttributes(attrs,
                    new int[]{ATTR_DATE_PICKER_MODE});
            if (a != null) {
                mode = a.getInt(0, MODE_CALENDAR);
                a.recycle();
            }
        }
        mDatePickerMode = mode;
    }

    /** 当前展示模式（MODE_SPINNER / MODE_CALENDAR）。 */
    public int getMode() {
        return mDatePickerMode;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        final float density = getResources() == null ? 1f
                : getResources().getDisplayMetrics().density;
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        final int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        int desiredWidth;
        int desiredHeight;
        if (mDatePickerMode == MODE_SPINNER) {
            // Spinner 内部布局按 match_parent 测量，wrap_content 在父约束下铺满。
            desiredWidth = widthMode == MeasureSpec.UNSPECIFIED
                    ? (int) (350f * density) : widthSize;
            desiredHeight = (int) (280f * density);
        } else {
            desiredWidth = (int) (350f * density);
            desiredHeight = (int) (431f * density);
        }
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
