package android.icu.text;

import java.util.Locale;
import android.icu.util.Measure;
import android.icu.util.MeasureUnit;
import android.icu.util.ULocale;

/** android.icu.text.MeasureFormat: formats Measure with ICU-ish unit labels. */
public class MeasureFormat extends java.text.Format {
    private static final long serialVersionUID = 1L;
    public enum FormatWidth { NARROW, SHORT, WIDE }
    private final ULocale locale;
    private final FormatWidth width;
    private final NumberFormat numberFormat;

    private MeasureFormat(ULocale locale, FormatWidth width, NumberFormat nf) {
        this.locale = locale != null ? locale : ULocale.getDefault();
        this.width = width != null ? width : FormatWidth.WIDE;
        this.numberFormat = nf != null ? nf : NumberFormat.getInstance(this.locale);
    }
    public static MeasureFormat getInstance(ULocale locale, FormatWidth width, NumberFormat nf) {
        return new MeasureFormat(locale, width, nf);
    }
    public static MeasureFormat getInstance(Locale locale, FormatWidth width, NumberFormat nf) {
        return new MeasureFormat(locale != null ? ULocale.forLocale(locale) : ULocale.getDefault(), width, nf);
    }
    public static MeasureFormat getInstance(ULocale locale, FormatWidth width) {
        return new MeasureFormat(locale, width, null);
    }
    public static MeasureFormat getInstance(Locale locale, FormatWidth width) {
        return new MeasureFormat(locale != null ? ULocale.forLocale(locale) : ULocale.getDefault(), width, null);
    }
    public NumberFormat getNumberFormat() { return numberFormat; }
    public FormatWidth getWidth() { return width; }
    public ULocale getLocale() { return locale; }

    public String format(Measure measure) {
        if (measure == null) return "";
        Number n = measure.getNumber();
        String num = n == null ? "" : numberFormat.format(n);
        MeasureUnit u = measure.getUnit();
        if (u == null) return num;
        return num + " " + unitLabel(u.getSubtype());
    }
    private static String unitLabel(String subtype) {
        if (subtype == null) return "";
        switch (subtype) {
            case "meter": return "m";
            case "kilometer": return "km";
            case "second": return "s";
            case "minute": return "min";
            case "hour": return "h";
            case "celsius": return "°C";
            case "fahrenheit": return "°F";
            case "kilometer-per-hour": return "km/h";
            case "kilogram": return "kg";
            case "gram": return "g";
            case "degree": return "°";
            default: return subtype.replace('-', ' ');
        }
    }
    @Override public StringBuffer format(Object obj, StringBuffer toAppendTo, java.text.FieldPosition pos) {
        if (obj instanceof Measure) return toAppendTo.append(format((Measure) obj));
        return toAppendTo.append(obj == null ? "" : obj.toString());
    }
    @Override public Object parseObject(String source, java.text.ParsePosition pos) {
        if (pos != null) pos.setErrorIndex(0);
        return null;
    }
}
