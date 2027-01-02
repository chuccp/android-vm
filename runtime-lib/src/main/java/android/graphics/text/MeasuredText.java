package android.graphics.text;

import android.graphics.Paint;

/** Minimal AOSP surface for android.graphics.text.MeasuredText. */
public final class MeasuredText {
    Paint paint;
    int length;

    private MeasuredText() {}

    public static final class Builder {
        private final char[] mText;
        private Paint mPaint;

        public Builder(char[] text) {
            mText = text;
        }

        public Builder setComputeHyphenation(boolean compute) {
            return this;
        }

        public Builder setComputeLayout(boolean compute) {
            return this;
        }

        public Builder appendStyleRun(Paint paint, int length, boolean isRtl) {
            if (paint != null) mPaint = paint;
            return this;
        }

        public MeasuredText build() {
            MeasuredText mt = new MeasuredText();
            mt.paint = mPaint;
            mt.length = mText == null ? 0 : mText.length;
            return mt;
        }
    }
}
