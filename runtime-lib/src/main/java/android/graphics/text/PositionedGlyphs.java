package android.graphics.text;

import android.graphics.fonts.Font;

import java.util.Arrays;

/** android.graphics.text.PositionedGlyphs（AOSP 公开面）。 */
public final class PositionedGlyphs {
    public static final float NO_OVERRIDE = 1.4E-45f;

    private final int mGlyphCount;
    private final Font[] mFonts;
    private final float mAdvance;
    private final float mAscent;
    private final float mDescent;
    private final float mOffsetX;
    private final float mOffsetY;

    PositionedGlyphs(int glyphCount, Font[] fonts, float advance, float ascent,
                     float descent, float offsetX, float offsetY) {
        this.mGlyphCount = Math.max(0, glyphCount);
        this.mFonts = fonts != null ? fonts : new Font[0];
        this.mAdvance = advance;
        this.mAscent = ascent;
        this.mDescent = descent;
        this.mOffsetX = offsetX;
        this.mOffsetY = offsetY;
    }

    public int glyphCount() {
        return mGlyphCount;
    }

    public Font getFont(int index) {
        if (index < 0 || index >= mGlyphCount) {
            throw new IndexOutOfBoundsException("glyph index " + index);
        }
        if (index < mFonts.length && mFonts[index] != null) {
            return mFonts[index];
        }
        return mFonts.length > 0 ? mFonts[0] : null;
    }

    public int getGlyphId(int index) {
        if (index < 0 || index >= mGlyphCount) {
            throw new IndexOutOfBoundsException("glyph index " + index);
        }
        return 0;
    }

    public float getGlyphX(int index) {
        if (index < 0 || index >= mGlyphCount) {
            throw new IndexOutOfBoundsException("glyph index " + index);
        }
        return mOffsetX;
    }

    public float getGlyphY(int index) {
        if (index < 0 || index >= mGlyphCount) {
            throw new IndexOutOfBoundsException("glyph index " + index);
        }
        return mOffsetY;
    }

    public boolean getFakeBold(int index) {
        return false;
    }

    public boolean getFakeItalic(int index) {
        return false;
    }

    public float getItalicOverride(int index) {
        return NO_OVERRIDE;
    }

    public float getWeightOverride(int index) {
        return NO_OVERRIDE;
    }

    public float getAdvance() {
        return mAdvance;
    }

    public float getAscent() {
        return mAscent;
    }

    public float getDescent() {
        return mDescent;
    }

    public float getOffsetX() {
        return mOffsetX;
    }

    public float getOffsetY() {
        return mOffsetY;
    }

    @Override
    public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof PositionedGlyphs)) return false;
        PositionedGlyphs g = (PositionedGlyphs) other;
        return mGlyphCount == g.mGlyphCount
                && Float.compare(mAdvance, g.mAdvance) == 0
                && Float.compare(mAscent, g.mAscent) == 0
                && Float.compare(mDescent, g.mDescent) == 0
                && Float.compare(mOffsetX, g.mOffsetX) == 0
                && Float.compare(mOffsetY, g.mOffsetY) == 0
                && Arrays.equals(mFonts, g.mFonts);
    }

    @Override
    public int hashCode() {
        int h = mGlyphCount;
        h = 31 * h + Float.floatToIntBits(mAdvance);
        h = 31 * h + Float.floatToIntBits(mAscent);
        h = 31 * h + Float.floatToIntBits(mDescent);
        h = 31 * h + Float.floatToIntBits(mOffsetX);
        h = 31 * h + Float.floatToIntBits(mOffsetY);
        return 31 * h + Arrays.hashCode(mFonts);
    }

    @Override
    public String toString() {
        return "PositionedGlyphs(glyphs=" + mGlyphCount + ", advance=" + mAdvance + ")";
    }
}
