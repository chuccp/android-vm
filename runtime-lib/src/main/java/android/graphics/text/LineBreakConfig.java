package android.graphics.text;

/** Minimal AOSP surface for android.graphics.text.LineBreakConfig. */
public final class LineBreakConfig {
    public static final int LINE_BREAK_STYLE_NONE = 0;
    public static final int LINE_BREAK_STYLE_SIMPLE = 1;
    public static final int LINE_BREAK_STYLE_HIGH_QUALITY = 2;
    public static final int LINE_BREAK_STYLE_BALANCED = 3;
    public static final int LINE_BREAK_WORD_STYLE_NONE = 0;
    public static final int LINE_BREAK_WORD_STYLE_PHRASE = 1;
    public static final int HYPHENATION_NONE = 0;
    public static final int HYPHENATION_NORMAL = 1;
    public static final int HYPHENATION_NORMAL_FAST = 2;
    public static final int HYPHENATION_FULL = 3;
    public static final int HYPHENATION_FULL_FAST = 4;

    private final int mLineBreakStyle;
    private final int mLineBreakWordStyle;
    private final int mHyphenation;

    private LineBreakConfig(int lineBreakStyle, int lineBreakWordStyle, int hyphenation) {
        this.mLineBreakStyle = lineBreakStyle;
        this.mLineBreakWordStyle = lineBreakWordStyle;
        this.mHyphenation = hyphenation;
    }

    public int getLineBreakStyle() { return mLineBreakStyle; }
    public int getLineBreakWordStyle() { return mLineBreakWordStyle; }
    public int getHyphenation() { return mHyphenation; }

    public static final class Builder {
        private int mLineBreakStyle = LINE_BREAK_STYLE_NONE;
        private int mLineBreakWordStyle = LINE_BREAK_WORD_STYLE_NONE;
        private int mHyphenation = HYPHENATION_NONE;

        public Builder() {}

        public Builder(LineBreakConfig config) {
            if (config != null) {
                mLineBreakStyle = config.mLineBreakStyle;
                mLineBreakWordStyle = config.mLineBreakWordStyle;
                mHyphenation = config.mHyphenation;
            }
        }

        public Builder setLineBreakStyle(int lineBreakStyle) {
            mLineBreakStyle = lineBreakStyle;
            return this;
        }

        public Builder setLineBreakWordStyle(int lineBreakWordStyle) {
            mLineBreakWordStyle = lineBreakWordStyle;
            return this;
        }

        public Builder setHyphenation(int hyphenation) {
            mHyphenation = hyphenation;
            return this;
        }

        public LineBreakConfig build() {
            return new LineBreakConfig(mLineBreakStyle, mLineBreakWordStyle, mHyphenation);
        }
    }
}
