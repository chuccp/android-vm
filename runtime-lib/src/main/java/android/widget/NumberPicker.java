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
    private int mMaxValue = 100;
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
}
