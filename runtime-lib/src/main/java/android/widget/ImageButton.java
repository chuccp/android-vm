package android.widget;

import android.content.Context;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.ImageButton（lib owner）。
 *
 * <p>Widget.Material.ImageButton 继承 Widget.ImageButton：clickable/focusable
 * 默认为 true，scaleType=center，背景 btn_default_material 自带 4dp 水平 /
 * 6dp 垂直 inset 及 8dp 水平 / 4dp 垂直内容 padding。wrap_content 下的尺寸
 * 由图片固有尺寸加这些默认 padding 决定。
 */
public class ImageButton extends ImageView {

    public ImageButton(Context context) {
        super(context);
        applyDefaultImageButtonMetrics(context);
    }

    public ImageButton(Context context, AttributeSet attrs) {
        super(context, attrs);
        applyDefaultImageButtonMetrics(context);
    }

    public ImageButton(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        applyDefaultImageButtonMetrics(context);
    }

    public ImageButton(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        applyDefaultImageButtonMetrics(context);
    }

    private void applyDefaultImageButtonMetrics(Context context) {
        float density = 1f;
        if (context != null && context.getResources() != null
                && context.getResources().getDisplayMetrics() != null) {
            density = context.getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        setClickable(true);
        setFocusable(true);
        setScaleType(ScaleType.CENTER);
        // AOSP 默认背景 btn_default_mtrl_shape 的 inset(4dp/6dp) 与
        // shape padding(8dp/4dp) 共同构成内容区默认 padding。
        int hpad = (int) (4f * density) + (int) (8f * density);
        int vpad = (int) (6f * density) + (int) (4f * density);
        setPadding(hpad, vpad, hpad, vpad);
    }
}
