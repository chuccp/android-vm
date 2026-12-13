package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.Switch（lib owner）。
 *
 * <p>继承 CompoundButton 的勾选状态面，文本/背景等显示态由 TextView/View 提供；
 * 真实开关控件由 UI 桥接在宿主侧物化。
 */
public class Switch extends CompoundButton {

    private CharSequence mTextOn = "";
    private CharSequence mTextOff = "";
    private boolean mShowText;

    public Switch(Context context) {
        super(context);
    }

    public Switch(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public Switch(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public Switch(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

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

    public void setShowText(boolean showText) {
        mShowText = showText;
    }

    public boolean getShowText() {
        return mShowText;
    }

    public void setThumbTintList(Object tint) {
    }

    public void setTrackTintList(Object tint) {
    }
}
