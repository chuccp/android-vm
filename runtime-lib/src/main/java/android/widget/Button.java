package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.Button（lib owner）：Android 类层次中的中间层。
 *
 * <p>平台 Button 的几何来自 style（Widget.Material.Button）：minWidth 88dp、
 * minHeight 48dp。lib 侧此前完全没有这两项，wrap_content 的按钮只按字高测量，
 * 宿主把节点物化成真 Button 后背景被压成一条细灰条、文字溢出按钮外。
 */
public class Button extends TextView {

    public Button(Context context) {
        super(context);
        applyDefaultButtonMetrics();
        applyDefaultButtonInteractive();
        applyDefaultButtonAllCaps();
        applyDefaultButtonTextColor();
        applyDefaultButtonTypeface();
    }

    public Button(Context context, AttributeSet attrs) {
        super(context, attrs);
        applyDefaultButtonMetrics();
        applyDefaultButtonInteractive();
        applyDefaultButtonAllCaps();
        applyDefaultButtonTextColor();
        applyDefaultButtonTypeface();
    }

    public Button(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        applyDefaultButtonMetrics();
        applyDefaultButtonInteractive();
        applyDefaultButtonAllCaps();
        applyDefaultButtonTextColor();
        applyDefaultButtonTypeface();
    }

    public Button(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        applyDefaultButtonMetrics();
        applyDefaultButtonInteractive();
        applyDefaultButtonAllCaps();
        applyDefaultButtonTextColor();
        applyDefaultButtonTypeface();
    }

    /**
     * Material 按钮的默认文本色（直装实测 #1C1C1C）。
     *
     * <p>XML 显式写 android:textColor 时 inflate 会在构造之后覆盖这里。
     */
    private void applyDefaultButtonTextColor() {
        int color = 0;
        final android.content.Context context = getContext();
        if (context != null) {
            color = android.content.VmContext.themeStyleColorAttribute(
                    context, android.R.attr.buttonStyle,
                    android.R.attr.textAppearance, android.R.attr.textColor, 0);
        }
        setTextColor(color != 0 ? color : 0xFF1C1C1C);
    }

    /**
     * 按钮大小写由主题 buttonStyle -> textAppearance -> textAllCaps 决定：
     * Material 主题默认 true，DeviceDefault 跟随系统 config_buttonTextAllCaps。
     * XML 显式 android:textAllCaps 会在 inflate 时覆盖这里的默认值。
     */
    private void applyDefaultButtonAllCaps() {
        final android.content.Context context = getContext();
        boolean allCaps = false;
        if (context != null) {
            allCaps = android.content.VmContext.themeStyleBoolAttribute(
                    context, android.R.attr.buttonStyle,
                    android.R.attr.textAppearance, android.R.attr.textAllCaps, false);
        }
        setAllCaps(allCaps);
    }

    /** 平台填充按钮默认使用 sans-serif-medium 字重。 */
    private void applyDefaultButtonTypeface() {
        setTypeface(android.graphics.Typeface.create("sans-serif-medium",
                android.graphics.Typeface.NORMAL));
    }

    /** Widget.Material.Button 默认 clickable/focusable=true。 */
    private void applyDefaultButtonInteractive() {
        setClickable(true);
        setFocusable(true);
    }

    /** 平台填充按钮的默认几何口径（88dp 最小宽、48dp 最小高、左右 13dp 内边距）。 */
    private void applyDefaultButtonMetrics() {
        final android.content.Context context = getContext();
        float density = 1f;
        if (context != null && context.getResources() != null) {
            density = context.getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        // 平台默认填充按钮：最小宽 88dp、最小高 48dp，左右 13dp 内容内边距，文字居中。
        setMinimumWidth(Math.round(88f * density));
        setMinimumHeight(Math.round(48f * density));
        int hpad = Math.round(13f * density);
        setPadding(hpad, 0, hpad, 0);
        setGravity(android.view.Gravity.CENTER);
    }
}
