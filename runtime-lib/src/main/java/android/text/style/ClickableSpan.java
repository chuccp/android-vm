package android.text.style;

import android.text.TextPaint;
import android.view.View;

/**
 * AOSP android.text.style.ClickableSpan：可点击区间。
 *
 * <p>绘制态按 AOSP 处理：套用 {@code TextPaint.linkColor} 并加下划线。
 */
public abstract class ClickableSpan extends CharacterStyle {

    public abstract void onClick(View widget);

    @Override
    public void updateDrawState(TextPaint ds) {
        if (ds == null) return;
        ds.setColor(ds.linkColor);
        ds.setUnderlineText(true);
    }
}
