package android.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.MotionEvent;

/** NumberPicker value/range surface materialized as the host picker. */
public class NumberPicker extends LinearLayout {
    private int mMinValue;
    private int mMaxValue = 100;
    private int mValue;
    private CharSequence mText = "0";
    private String[] mDisplayedValues;
    private android.widget.NumberPicker$Formatter mFormatter;
    private android.widget.NumberPicker$OnValueChangeListener mOnValueChangeListener;
    private android.widget.NumberPicker$OnScrollListener mOnScrollListener;
    private boolean mWrapSelectorWheel = true;
    private int mSelectionDividerHeight = 2;
    private int mTextColor = 0xff000000;
    private float mTextSize = 30f;
    private long mLongPressUpdateInterval = 100L;

    public NumberPicker(Context context) {
        super(context);
    }

    public NumberPicker(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public NumberPicker(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public NumberPicker(Context context, AttributeSet attrs, int defStyleAttr,
                        int defStyleRes) {
        this(context, attrs, defStyleAttr);
    }

    public void setMinValue(int value) {
        mMinValue = value;
        setValue(mValue);
    }

    public int getMinValue() {
        return mMinValue;
    }

    public void setMaxValue(int value) {
        if (value < mMinValue) {
            throw new IllegalArgumentException("maxValue must be >= minValue");
        }
        mMaxValue = value;
        setValue(mValue);
    }

    public int getMaxValue() {
        return mMaxValue;
    }

    public void setValue(int value) {
        int old = mValue;
        int clamped = Math.max(mMinValue, Math.min(value, mMaxValue));
        mValue = clamped;
        updateText();
        if (old != mValue && mOnValueChangeListener != null) {
            mOnValueChangeListener.onValueChange(this, old, mValue);
        }
    }

    public int getValue() {
        return mValue;
    }

    public void setWrapSelectorWheel(boolean wrap) {
        mWrapSelectorWheel = wrap;
    }

    public boolean getWrapSelectorWheel() { return mWrapSelectorWheel; }

    public void setDisplayedValues(String[] values) {
        if (values != null && values.length != mMaxValue - mMinValue + 1) {
            throw new IllegalArgumentException(
                    "Displayed values array size must equal the range size");
        }
        mDisplayedValues = values == null ? null : values.clone();
        updateText();
    }

    public String[] getDisplayedValues() {
        return mDisplayedValues == null ? null : mDisplayedValues.clone();
    }

    public void setFormatter(android.widget.NumberPicker$Formatter formatter) {
        mFormatter = formatter;
        updateText();
    }

    public void setOnValueChangedListener(
            android.widget.NumberPicker$OnValueChangeListener listener) {
        mOnValueChangeListener = listener;
    }

    public void setOnScrollListener(android.widget.NumberPicker$OnScrollListener listener) {
        mOnScrollListener = listener;
    }

    public void setSelectionDividerHeight(int height) {
        mSelectionDividerHeight = Math.max(0, height);
    }
    public int getSelectionDividerHeight() { return mSelectionDividerHeight; }
    public void setTextColor(int color) { mTextColor = color; }
    public int getTextColor() { return mTextColor; }
    public void setTextSize(float size) { mTextSize = Math.max(1f, size); }
    public float getTextSize() { return mTextSize; }
    public int getSolidColor() { return 0xfff5f5f5; }
    public void setOnLongPressUpdateInterval(long intervalMillis) {
        mLongPressUpdateInterval = Math.max(0L, intervalMillis);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getAction() == KeyEvent.ACTION_DOWN) {
            if (event.getKeyCode() == KeyEvent.KEYCODE_DPAD_UP) {
                step(1);
                return true;
            }
            if (event.getKeyCode() == KeyEvent.KEYCODE_DPAD_DOWN) {
                step(-1);
                return true;
            }
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean performClick() {
        super.performClick();
        step(1);
        return true;
    }

    @Override
    public boolean performLongClick() {
        super.performLongClick();
        step(mLongPressUpdateInterval > 0 ? 1 : 0);
        return true;
    }

    @Override
    public void scrollBy(int x, int y) {
        if (y != 0) step(y > 0 ? -1 : 1);
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN
                && mOnScrollListener != null) {
            mOnScrollListener.onScrollStateChange(
                    this, android.widget.NumberPicker$OnScrollListener.SCROLL_STATE_TOUCH_SCROLL);
        } else if ((event.getActionMasked() == MotionEvent.ACTION_UP
                || event.getActionMasked() == MotionEvent.ACTION_CANCEL)
                && mOnScrollListener != null) {
            mOnScrollListener.onScrollStateChange(
                    this, android.widget.NumberPicker$OnScrollListener.SCROLL_STATE_IDLE);
        }
        return super.dispatchTouchEvent(event);
    }

    private void step(int delta) {
        if (delta == 0) return;
        int next = mValue + delta;
        if (mWrapSelectorWheel) {
            int count = mMaxValue - mMinValue + 1;
            if (count > 0) next = mMinValue + Math.floorMod(next - mMinValue, count);
        }
        setValue(next);
    }

    private void updateText() {
        if (mDisplayedValues != null) {
            int index = mValue - mMinValue;
            if (index >= 0 && index < mDisplayedValues.length) {
                mText = mDisplayedValues[index];
                return;
            }
        }
        mText = mFormatter == null ? Integer.toString(mValue) : mFormatter.format(mValue);
    }
}
