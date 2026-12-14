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
        applyDefaultButtonAllCaps();
        applyDefaultButtonTextColor();
    }

    public Button(Context context, AttributeSet attrs) {
        super(context, attrs);
        applyDefaultButtonMetrics();
        applyDefaultButtonAllCaps();
        applyDefaultButtonTextColor();
    }

    public Button(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        applyDefaultButtonMetrics();
        applyDefaultButtonAllCaps();
        applyDefaultButtonTextColor();
    }

    public Button(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        applyDefaultButtonMetrics();
        applyDefaultButtonAllCaps();
        applyDefaultButtonTextColor();
    }

    /**
     * Material 按钮的默认文本色（直装实测 #1C1C1C）。
     *
     * <p>XML 显式写 android:textColor 时 inflate 会在构造之后覆盖这里。
     */
    private void applyDefaultButtonTextColor() {
        setTextColor(0xFF1C1C1C);
    }

    /**
     * AOSP api21+ 的 Material buttonStyle 默认 {@code textAllCaps=true}。
     *
     * <p>XML 里没有写 android:textAllCaps，直装靠主题默认值把按钮文字显示成
     * "SHOW VM DIALOG"；lib 侧此前没有这个默认值，桥接下按钮停在 "Show VM dialog"。
     * XML 显式写 android:textAllCaps="false" 时，inflate 会在构造之后覆盖这里。
     */
    private void applyDefaultButtonAllCaps() {
        setAllCaps(true);
    }

    /** AOSP Widget.Material.Button 的最小尺寸口径（88dp x 48dp）。 */
    private void applyDefaultButtonMetrics() {
        final android.content.Context context = getContext();
        float density = 1f;
        if (context != null && context.getResources() != null) {
            density = context.getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        setMinimumWidth(Math.round(88f * density));
        setMinimumHeight(Math.round(48f * density));
    }
}
