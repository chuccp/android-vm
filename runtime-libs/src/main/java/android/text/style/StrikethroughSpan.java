package android.text.style;

import android.graphics.Paint;
import android.text.TextPaint;

/** Strikethrough character span. */
public class StrikethroughSpan extends CharacterStyle {
    @Override
    public void updateDrawState(TextPaint ds) {
        int flags = ds.getFlags();
        ds.setFlags(flags | Paint.STRIKE_THRU_TEXT_FLAG);
    }
}
