package android.graphics.text;

import android.graphics.Paint;

/** Minimal AOSP surface for android.graphics.text.LineBreaker. */
public final class LineBreaker {
    private int mBreakStrategy;
    private int mHyphenationFrequency;

    private LineBreaker() {}

    public static final class Builder {
        private int mBreakStrategy;
        private int mHyphenationFrequency;

        public Builder() {}

        public Builder setBreakStrategy(int strategy) {
            mBreakStrategy = strategy;
            return this;
        }

        public Builder setHyphenationFrequency(int frequency) {
            mHyphenationFrequency = frequency;
            return this;
        }

        public LineBreaker build() {
            LineBreaker b = new LineBreaker();
            b.mBreakStrategy = mBreakStrategy;
            b.mHyphenationFrequency = mHyphenationFrequency;
            return b;
        }
    }

    public static final class ParagraphConstraints {
        private float mWidth;

        public ParagraphConstraints() {}

        public void setWidth(float width) {
            mWidth = width;
        }

        public float getWidth() {
            return mWidth;
        }
    }

    public static final class Result {
        int mLineCount;
        float[] mAscent = new float[1];
        float[] mDescent = new float[1];
        float[] mWidths = new float[1];

        private Result() {}

        public int getLineCount() {
            return mLineCount;
        }

        public float getLineAscent(int lineIndex) {
            return mAscent != null && lineIndex >= 0 && lineIndex < mAscent.length
                    ? mAscent[lineIndex] : 0f;
        }

        public float getLineDescent(int lineIndex) {
            return mDescent != null && lineIndex >= 0 && lineIndex < mDescent.length
                    ? mDescent[lineIndex] : 0f;
        }

        public float[] getLineWidths() {
            return mWidths;
        }
    }

    public Result computeLineBreaks(MeasuredText measuredText,
                                    ParagraphConstraints constraints, int flags) {
        float size = 16f;
        if (measuredText != null && measuredText.paint != null) {
            size = measuredText.paint.getTextSize();
        }
        Result result = new Result();
        result.mLineCount = 1;
        result.mAscent[0] = -0.8f * size;
        result.mDescent[0] = 0.2f * size;
        result.mWidths[0] = constraints != null ? constraints.mWidth : 0f;
        return result;
    }
}
