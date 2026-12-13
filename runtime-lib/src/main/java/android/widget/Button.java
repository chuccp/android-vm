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
    }

    public Button(Context context, AttributeSet attrs) {
        super(context, attrs);
        applyDefaultButtonMetrics();
    }

    public Button(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        applyDefaultButtonMetrics();
    }

    public Button(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        applyDefaultButtonMetrics();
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
