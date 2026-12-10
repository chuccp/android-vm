package android.text;

import android.graphics.text.LineBreakConfig;

public final class PrecomputedText$Params {
    private final TextPaint mTextPaint;
    private final TextDirectionHeuristic mTextDirection;
    private final int mBreakStrategy;
    private final int mHyphenationFrequency;
    private final LineBreakConfig mLineBreakConfig;

    public PrecomputedText$Params(TextPaint paint, TextDirectionHeuristic direction,
                                  int breakStrategy, int hyphenationFrequency,
                                  LineBreakConfig lineBreakConfig) {
        mTextPaint = paint != null ? new TextPaint(paint) : new TextPaint();
        mTextDirection = direction != null
                ? direction : TextDirectionHeuristics.FIRSTSTRONG_LTR;
        mBreakStrategy = breakStrategy;
        mHyphenationFrequency = hyphenationFrequency;
        mLineBreakConfig = lineBreakConfig != null
                ? lineBreakConfig : new LineBreakConfig();
    }

    public TextPaint getTextPaint() { return mTextPaint; }
    public TextDirectionHeuristic getTextDirection() { return mTextDirection; }
    public int getBreakStrategy() { return mBreakStrategy; }
    public int getHyphenationFrequency() { return mHyphenationFrequency; }
    public LineBreakConfig getLineBreakConfig() { return mLineBreakConfig; }

    @Override
    public boolean equals(Object o) {
        if (!(o instanceof PrecomputedText$Params)) return false;
        PrecomputedText$Params other = (PrecomputedText$Params) o;
        return mBreakStrategy == other.mBreakStrategy
                && mHyphenationFrequency == other.mHyphenationFrequency
                && mTextDirection == other.mTextDirection
                && mTextPaint.getTextSize() == other.mTextPaint.getTextSize();
    }

    @Override
    public int hashCode() {
        return 31 * Float.floatToIntBits(mTextPaint.getTextSize())
                + 17 * mBreakStrategy + mHyphenationFrequency;
    }

    @Override
    public String toString() {
        return "Params{textSize=" + mTextPaint.getTextSize()
                + ", breakStrategy=" + mBreakStrategy
                + ", hyphenationFrequency=" + mHyphenationFrequency + '}';
    }
}
