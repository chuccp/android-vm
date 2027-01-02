package android.widget;

import android.content.Context;

/**
 * Guest 侧 android.widget.NumberPicker（lib owner）。
 *
 * <p>状态面 + OnValueChangeListener。
 */
public class NumberPicker extends FrameLayout {

    public NumberPicker(Context context) {
        super(context);
    }

    public NumberPicker(Context context, android.util.AttributeSet attrs) {
        super(context, attrs);
    }

    public NumberPicker(Context context, android.util.AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public NumberPicker(Context context, android.util.AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    public interface OnValueChangeListener {
        void onValueChange(NumberPicker picker, int oldVal, int newVal);
    }

    private OnValueChangeListener mOnValueChangeListener;
    private int mMinValue;
    private int mMaxValue;
    private int mValue;

    public void setOnValueChangedListener(OnValueChangeListener listener) {
        mOnValueChangeListener = listener;
    }

    public void setMinValue(int minValue) {
        mMinValue = minValue;
    }

    public void setMaxValue(int maxValue) {
        mMaxValue = maxValue;
    }

    public int getMinValue() {
        return mMinValue;
    }

    public int getMaxValue() {
        return mMaxValue;
    }

    public void setValue(int value) {
        mValue = value;
    }

    public int getValue() {
        return mValue;
    }

    public void setWrapSelectorWheel(boolean wrap) {
    }

    public void setDisplayedValues(String[] displayedValues) {
    }

    private int dp(float value) {
        float density = 1f;
        if (getContext() != null && getContext().getResources() != null) {
            density = getContext().getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        return Math.round(value * density);
    }

    /**
     * AOSP Widget.Material.NumberPicker 默认内部尺寸：
     * internalMinWidth = 64dp，internalMaxHeight = 180dp。
     * 未显式指定尺寸时按该固有尺寸测量，否则 wrap_content 会退化成 0。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int desiredWidth = dp(64f) + getPaddingLeft() + getPaddingRight();
        int desiredHeight = dp(180f) + getPaddingTop() + getPaddingBottom();
        int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        int widthSize = MeasureSpec.getSize(widthMeasureSpec);
        int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        int width = widthMode == MeasureSpec.EXACTLY ? widthSize
                : (widthMode == MeasureSpec.AT_MOST
                        ? Math.min(desiredWidth, widthSize) : desiredWidth);
        int height = heightMode == MeasureSpec.EXACTLY ? heightSize
                : (heightMode == MeasureSpec.AT_MOST
                        ? Math.min(desiredHeight, heightSize) : desiredHeight);
        setMeasuredDimension(width, height);
    }
}
