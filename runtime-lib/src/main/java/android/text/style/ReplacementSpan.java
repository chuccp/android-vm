package android.text.style;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.text.TextPaint;

/**
 * AOSP android.text.style.ReplacementSpan：用自定义绘制替换区间文本的 span 基类。
 *
 * <p>VM 排版与绘制面不逐 span 自绘：{@link #getSize} 的宽度参与度量，
 * {@link #draw} 保留 AOSP 签名（子类可自行绘制；未绘制时区间留空）。
 */
public abstract class ReplacementSpan extends MetricAffectingSpan {

    public abstract int getSize(Paint paint, CharSequence text, int start, int end,
                                Paint.FontMetricsInt fm);

    public abstract void draw(Canvas canvas, CharSequence text, int start, int end,
                              float x, int top, int y, int bottom, Paint paint);

    @Override
    public void updateMeasureState(TextPaint textPaint) {
    }

    @Override
    public void updateDrawState(TextPaint tp) {
    }
}
