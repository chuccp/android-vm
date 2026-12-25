package android.icu.text;

import java.util.Locale;
import android.icu.util.ULocale;

/** android.icu.text.CompactDecimalFormat facade (short/long abbreviated decimal). */
public class CompactDecimalFormat extends NumberFormat {
    private static final long serialVersionUID = 1L;
    public enum CompactStyle { LONG, SHORT }
    private final CompactStyle style;

    private CompactDecimalFormat(Locale locale, CompactStyle style) {
        super(java.text.NumberFormat.getNumberInstance(locale != null ? locale : Locale.getDefault()));
        this.style = style != null ? style : CompactStyle.SHORT;
    }
    public static CompactDecimalFormat getInstance(ULocale locale, CompactStyle style) {
        return new CompactDecimalFormat(locale != null ? locale.toLocale() : Locale.getDefault(), style);
    }
    public static CompactDecimalFormat getInstance(Locale locale, CompactStyle style) {
        return new CompactDecimalFormat(locale, style);
    }
    public CompactStyle getCompactStyle() { return style; }
    @Override public String format(double number) {
        double abs = Math.abs(number);
        if (abs >= 1e8) return super.format(number / 1e8) + (style == CompactStyle.SHORT ? "亿" : " 亿");
        if (abs >= 1e4) return super.format(number / 1e4) + (style == CompactStyle.SHORT ? "万" : " 万");
        return super.format(number);
    }
}
