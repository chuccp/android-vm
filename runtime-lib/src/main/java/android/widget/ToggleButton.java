package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.ToggleButton（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link CompoundButton} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class ToggleButton extends CompoundButton {

    public ToggleButton(Context context) {
        super(context);
        applyDefaultStateText();
    }

    public ToggleButton(Context context, AttributeSet attrs) {
        super(context, attrs);
        applyDefaultStateText();
    }

    public ToggleButton(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        applyDefaultStateText();
    }

    public ToggleButton(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        applyDefaultStateText();
    }

    private void applyDefaultStateText() {
        applyDefaultToggleBackground();
        setTextOn("ON");
        setTextOff("OFF");
    }

    /**
     * AOSP ToggleButton 使用 defStyleAttr=buttonStyleToggle；其默认样式链的
     * background 是 toggle 按钮底板，绘制由宿主按该背景资源完成。
     */
    private void applyDefaultToggleBackground() {
        if (getBackground() != null) return;
        int resId = android.content.VmContext.themeStyleResourceAttribute(
                getContext(), android.R.attr.buttonStyleToggle,
                android.R.attr.background, 0);
        if (resId != 0) {
            setBackgroundResource(resId);
        }
    }

    /**
     * AOSP ToggleButton 在 checked 变化时用 textOn/textOff 更新显示文案；
     * 只设置 setTextOn/Off 不会刷新当前显示（直装实测：初始 ON，点击后
     * 才显示 Compat OFF）。宿主据此同步节点文本。
     */
    @Override
    public void setChecked(boolean checked) {
        super.setChecked(checked);
        syncTextState();
    }

    @Override
    protected void onFinishInflate() {
        super.onFinishInflate();
        syncTextState();
    }

    private void syncTextState() {
        CharSequence stateText = isChecked() ? getTextOn() : getTextOff();
        if (stateText != null && stateText.length() > 0) {
            setText(stateText);
        }
    }
}
