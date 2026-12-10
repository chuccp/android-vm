package android.graphics.text;

import android.os.Parcel;
import android.os.Parcelable;

public final class LineBreakConfig implements Parcelable {
    public static final int HYPHENATION_UNSPECIFIED = 0;
    public static final int HYPHENATION_DISABLED = 1;
    public static final int HYPHENATION_ENABLED = 2;
    public static final int LINE_BREAK_STYLE_UNSPECIFIED = 0;
    public static final int LINE_BREAK_STYLE_NONE = 1;
    public static final int LINE_BREAK_STYLE_STRICT = 2;
    public static final int LINE_BREAK_STYLE_LOOSE = 3;
    public static final int LINE_BREAK_STYLE_NORMAL = 4;
    public static final int LINE_BREAK_STYLE_NO_BREAK = 5;
    public static final int LINE_BREAK_STYLE_AUTO = 6;
    public static final int LINE_BREAK_WORD_STYLE_UNSPECIFIED = 0;
    public static final int LINE_BREAK_WORD_STYLE_NONE = 1;
    public static final int LINE_BREAK_WORD_STYLE_PHRASE = 2;
    public static final int LINE_BREAK_WORD_STYLE_AUTO = 3;

    private final int mLineBreakStyle;
    private final int mLineBreakWordStyle;
    private final int mHyphenation;

    public LineBreakConfig() {
        this(LINE_BREAK_STYLE_UNSPECIFIED, LINE_BREAK_WORD_STYLE_UNSPECIFIED,
                HYPHENATION_UNSPECIFIED);
    }

    public LineBreakConfig(int lineBreakStyle, int lineBreakWordStyle, int hyphenation) {
        mLineBreakStyle = lineBreakStyle;
        mLineBreakWordStyle = lineBreakWordStyle;
        mHyphenation = hyphenation;
    }

    public int getLineBreakStyle() { return mLineBreakStyle; }
    public int getLineBreakWordStyle() { return mLineBreakWordStyle; }
    public int getHyphenation() { return mHyphenation; }

    public LineBreakConfig merge(LineBreakConfig other) {
        if (other == null) return this;
        return new LineBreakConfig(
                mLineBreakStyle == LINE_BREAK_STYLE_UNSPECIFIED
                        ? other.mLineBreakStyle : mLineBreakStyle,
                mLineBreakWordStyle == LINE_BREAK_WORD_STYLE_UNSPECIFIED
                        ? other.mLineBreakWordStyle : mLineBreakWordStyle,
                mHyphenation == HYPHENATION_UNSPECIFIED
                        ? other.mHyphenation : mHyphenation);
    }

    @Override
    public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mLineBreakStyle);
        dest.writeInt(mLineBreakWordStyle);
        dest.writeInt(mHyphenation);
    }

    public static final Parcelable.Creator<LineBreakConfig> CREATOR =
            new Parcelable.Creator<LineBreakConfig>() {
                @Override
                public LineBreakConfig createFromParcel(Parcel source) {
                    return new LineBreakConfig(source.readInt(), source.readInt(),
                            source.readInt());
                }

                @Override
                public LineBreakConfig[] newArray(int size) {
                    return new LineBreakConfig[size];
                }
            };
}
