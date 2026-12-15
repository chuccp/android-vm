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
        setAllCaps(false);
    }

    public Switch(Context context, AttributeSet attrs) {
        super(context, attrs);
        setAllCaps(false);
    }

    public Switch(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        setAllCaps(false);
    }

    public Switch(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        setAllCaps(false);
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

    /**
     * AOSP 的 Switch 宽度里含滑块+轨道（mSwitchWidth 来自 thumb/track drawable），
     * 文本只占剩余部分。lib 此前直接沿用 TextView 的"文本宽"测量，导出的节点
     * 宽度只有字宽，宿主真 Switch 在同样宽度里再扣掉滑块，标签被挤成三行
     * （实测 "Switch enabled" 折成 "Switch / enable / d"）。这里补一份滑块预留。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
        final int widthMode = MeasureSpec.getMode(widthMeasureSpec);
        if (widthMode == MeasureSpec.EXACTLY) return;
        float density = 1f;
        if (getContext() != null && getContext().getResources() != null) {
            density = getContext().getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        // 滑块+轨道+间距的近似（Material 开关本体约 52dp 宽，留 8dp 间距）。
        final int switchAllowance = Math.round(60f * density);
        final int width = getMeasuredWidth() + switchAllowance;
        final int limit = widthMode == MeasureSpec.AT_MOST
                ? Math.min(width, MeasureSpec.getSize(widthMeasureSpec)) : width;
        setMeasuredDimension(limit, getMeasuredHeight());
    }

    public void setThumbTintList(Object tint) {
    }

    public void setTrackTintList(Object tint) {
    }
}
