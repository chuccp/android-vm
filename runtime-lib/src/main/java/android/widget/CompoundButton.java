package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.CompoundButton（lib owner）。
 *
 * <p>只保留勾选状态与监听器登记；真实控件由 UI 桥接在宿主侧物化。
 */
public abstract class CompoundButton extends Button {

    /** AOSP 同形：勾选变化监听器。 */
    public interface OnCheckedChangeListener {
        void onCheckedChanged(CompoundButton buttonView, boolean isChecked);
    }

    private boolean mChecked;
    private OnCheckedChangeListener mOnCheckedChangeListener;

    public CompoundButton(Context context) {
        super(context);
    }

    public CompoundButton(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public CompoundButton(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public CompoundButton(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private CharSequence mTextOn = "";
    private CharSequence mTextOff = "";

    /** AOSP 同形：开关两态文案（ToggleButton 继承使用）。 */
    public void setTextOn(CharSequence textOn) {
        mTextOn = textOn == null ? "" : textOn;
    }

    public CharSequence getTextOn() {
        return mTextOn;
    }

    public void setTextOff(CharSequence textOff) {
        mTextOff = textOff == null ? "" : textOff;
    }

    public CharSequence getTextOff() {
        return mTextOff;
    }

    public void setChecked(boolean checked) {
        if (mChecked == checked) return;
        mChecked = checked;
        if (mOnCheckedChangeListener != null) {
            mOnCheckedChangeListener.onCheckedChanged(this, mChecked);
        }
    }

    public boolean isChecked() {
        return mChecked;
    }

    public void toggle() {
        setChecked(!mChecked);
    }

    public void setOnCheckedChangeListener(OnCheckedChangeListener listener) {
        mOnCheckedChangeListener = listener;
    }
}
