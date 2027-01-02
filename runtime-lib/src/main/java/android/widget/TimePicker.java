package android.widget;

import android.content.Context;
import android.content.res.TypedArray;

/**
 * Guest 侧 android.widget.TimePicker（lib owner）。
 *
 * <p>状态面 + OnTimeChangedListener。真正绘制由宿主原生 TimePicker 完成；
 * 本类同步展示模式与 wrap_content 测量口径。
 */
public class TimePicker extends FrameLayout {

    public static final int MODE_SPINNER = 1;
    public static final int MODE_CLOCK = 2;

    private static final int ATTR_TIME_PICKER_MODE = 0x010104b4;

    private final int mTimePickerMode;

    public TimePicker(Context context) {
        this(context, null);
    }

    public TimePicker(Context context, android.util.AttributeSet attrs) {
        this(context, attrs, 0x0101049d);
    }

    public TimePicker(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }

    public TimePicker(Context context, android.util.AttributeSet attrs,
                      int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        int mode = MODE_CLOCK;
        if (attrs != null) {
            TypedArray a = context.obtainStyledAttributes(attrs,
                    new int[]{ATTR_TIME_PICKER_MODE});
            if (a != null) {
                mode = a.getInt(0, MODE_CLOCK);
                a.recycle();
            }
        }
        mTimePickerMode = mode;
        java.util.Calendar now = java.util.Calendar.getInstance();
        mHour = now.get(java.util.Calendar.HOUR_OF_DAY);
        mMinute = now.get(java.util.Calendar.MINUTE);
    }

    /** 当前展示模式（MODE_SPINNER / MODE_CLOCK）。 */
    public int getMode() {
        return mTimePickerMode;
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
        if (mTimePickerMode == MODE_SPINNER) {
            desiredWidth = (int) (255.7f * density);
            desiredHeight = (int) (212.2f * density);
        } else {
            desiredWidth = widthMode == MeasureSpec.UNSPECIFIED
                    ? (int) (411.4f * density) : widthSize;
            desiredHeight = (int) (388.6f * density);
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
