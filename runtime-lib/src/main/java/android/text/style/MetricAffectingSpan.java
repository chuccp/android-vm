package android.text.style;

import android.text.TextPaint;

/**
 * AOSP android.text.style.MetricAffectingSpan：同时影响度量（换行/宽度）与外观的 span 基类。
 */
public abstract class MetricAffectingSpan extends CharacterStyle implements UpdateLayout {

    public abstract void updateMeasureState(TextPaint textPaint);
}
