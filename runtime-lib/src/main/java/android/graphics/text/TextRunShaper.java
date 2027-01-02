package android.graphics.text;

import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.VmHostFonts;
import android.graphics.fonts.Font;
import android.graphics.fonts.SystemFonts;

/** android.graphics.text.TextRunShaper（AOSP 公开面，宿主 Minikin shaping）。 */
public class TextRunShaper {
    public static PositionedGlyphs shapeTextRun(
            char[] text, int start, int end, int contextStart, int contextEnd,
            float xOffset, float yOffset, boolean isRtl, Paint paint) {
        if (text == null) throw new NullPointerException("text");
        if (start < 0 || end < start || end > text.length) {
            throw new IndexOutOfBoundsException("start=" + start + " end=" + end);
        }
        return shapeInternal(new String(text, start, end - start),
                xOffset, yOffset, paint);
    }

    public static PositionedGlyphs shapeTextRun(
            CharSequence text, int start, int end, int contextStart, int contextEnd,
            float xOffset, float yOffset, boolean isRtl, Paint paint) {
        if (text == null) throw new NullPointerException("text");
        if (start < 0 || end < start || end > text.length()) {
            throw new IndexOutOfBoundsException("start=" + start + " end=" + end);
        }
        return shapeInternal(text.subSequence(start, end).toString(),
                xOffset, yOffset, paint);
    }

    private static PositionedGlyphs shapeInternal(
            String text, float xOffset, float yOffset, Paint paint) {
        long handle = 0L;
        float sizePx = 16f;
        if (paint != null) {
            Typeface typeface = paint.getTypeface();
            handle = typeface != null ? typeface.nativeHandle() : 0L;
            sizePx = paint.getTextSize();
        }

        int glyphCount = 0;
        String fontPath = null;
        if (!text.isEmpty() && VmHostFonts.available()) {
            int[] outCount = new int[1];
            fontPath = VmHostFonts.shapeTextRun(handle, sizePx, text, outCount);
            glyphCount = outCount[0] > 0 ? outCount[0] : text.length();
        } else if (!text.isEmpty()) {
            glyphCount = text.length();
        }

        Font font = null;
        if (fontPath != null && !fontPath.isEmpty()) {
            font = new Font.Builder(new java.io.File(fontPath)).build();
        }
        if (font == null && glyphCount > 0) {
            font = fallbackFont();
        }

        Font[] fonts = new Font[glyphCount];
        for (int i = 0; i < glyphCount; i++) {
            fonts[i] = font;
        }

        float advance = paint != null ? paint.measureText(text) : 0f;
        float ascent = 0f;
        float descent = 0f;
        if (paint != null) {
            Paint.FontMetricsInt fm = paint.getFontMetricsInt();
            ascent = fm.ascent;
            descent = fm.descent;
        }
        return new PositionedGlyphs(glyphCount, fonts, advance, ascent, descent,
                xOffset, yOffset);
    }

    private static Font fallbackFont() {
        java.util.Set<Font> fonts = SystemFonts.getAvailableFonts();
        Font first = null;
        for (Font font : fonts) {
            if (first == null) first = font;
            java.io.File file = font.getFile();
            if (file != null && file.getName().startsWith("Roboto")) {
                return font;
            }
        }
        return first;
    }
}
