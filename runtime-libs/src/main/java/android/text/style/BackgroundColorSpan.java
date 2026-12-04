package android.text.style;

import android.text.TextPaint;

/** Character-level background color span. */
public class BackgroundColorSpan extends CharacterStyle {
    private final int mColor;

    public BackgroundColorSpan(int color) {
        mColor = color;
    }

    public int getBackgroundColor() {
        return mColor;
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        ds.bgColor = mColor;
    }
}
