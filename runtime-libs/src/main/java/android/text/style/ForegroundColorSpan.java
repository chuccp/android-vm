package android.text.style;

import android.text.TextPaint;

/** Character-level foreground color span. */
public class ForegroundColorSpan extends CharacterStyle {
    private final int mColor;

    public ForegroundColorSpan(int color) {
        mColor = color;
    }

    public int getForegroundColor() {
        return mColor;
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        ds.setColor(mColor);
    }
}
