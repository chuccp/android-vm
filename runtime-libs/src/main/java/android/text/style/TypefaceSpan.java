package android.text.style;

import android.graphics.Typeface;
import android.text.TextPaint;

/** Named family span used by inline code in Markdown. */
public class TypefaceSpan extends MetricAffectingSpan {
    private final String mFamily;

    public TypefaceSpan(String family) {
        mFamily = family;
    }

    public String getFamily() {
        return mFamily;
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        Typeface base = "monospace".equalsIgnoreCase(mFamily)
                ? Typeface.MONOSPACE : Typeface.DEFAULT;
        ds.setTypeface(base);
    }

    @Override
    public void updateMeasureState(TextPaint paint) {
        updateDrawState(paint);
    }
}
