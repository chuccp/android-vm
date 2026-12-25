package android.icu.text;

import java.util.Locale;
import android.icu.util.ULocale;

/** android.icu.text.SimpleDateFormat facade over java.text.SimpleDateFormat. */
public class SimpleDateFormat extends DateFormat {
    private static final long serialVersionUID = 1L;

    public SimpleDateFormat() { super(new java.text.SimpleDateFormat()); }
    public SimpleDateFormat(String pattern) { super(new java.text.SimpleDateFormat(pattern)); }
    public SimpleDateFormat(String pattern, ULocale locale) {
        super(new java.text.SimpleDateFormat(pattern, locale != null ? locale.toLocale() : Locale.getDefault()));
    }
    public SimpleDateFormat(String pattern, Locale locale) {
        super(new java.text.SimpleDateFormat(pattern, locale != null ? locale : Locale.getDefault()));
    }
    public SimpleDateFormat(String pattern, ULocale locale, ULocale numberingLocale) {
        this(pattern, locale);
    }
    public SimpleDateFormat(String pattern, DateFormatSymbols formatSymbols) {
        this(pattern);
    }
    public SimpleDateFormat(String pattern, DecimalFormatSymbols symbols) {
        this(pattern);
    }
    public SimpleDateFormat(java.text.DateFormat delegate) { super(delegate); }

    private java.text.SimpleDateFormat sdf() { return (java.text.SimpleDateFormat) delegate; }
    public String toPattern() { return sdf().toPattern(); }
    public void applyPattern(String pattern) { sdf().applyPattern(pattern); }
    public void set2DigitYearStart(java.util.Date startDate) { sdf().set2DigitYearStart(startDate); }
}
