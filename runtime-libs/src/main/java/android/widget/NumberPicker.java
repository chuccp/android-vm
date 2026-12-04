package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/** NumberPicker value/range surface materialized as the host picker. */
public class NumberPicker extends LinearLayout {
    private int mMinValue;
    private int mMaxValue = 100;
    private int mValue;
    private CharSequence mText = "0";

    public NumberPicker(Context context) {
        super(context);
    }

    public NumberPicker(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public NumberPicker(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public void setMinValue(int value) {
        mMinValue = value;
        setValue(mValue);
    }

    public int getMinValue() {
        return mMinValue;
    }

    public void setMaxValue(int value) {
        mMaxValue = value;
        setValue(mValue);
    }

    public int getMaxValue() {
        return mMaxValue;
    }

    public void setValue(int value) {
        mValue = Math.max(mMinValue, Math.min(value, mMaxValue));
        mText = Integer.toString(mValue);
    }

    public int getValue() {
        return mValue;
    }

    public void setWrapSelectorWheel(boolean wrap) {
    }
}
