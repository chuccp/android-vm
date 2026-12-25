package android.icu.util;

import java.util.Locale;

/** android.icu.util.Currency facade over java.util.Currency. */
public class Currency implements java.io.Serializable {
    private final java.util.Currency delegate;
    private Currency(java.util.Currency c) { this.delegate = c; }
    public static Currency getInstance(String currencyCode) {
        try { return new Currency(java.util.Currency.getInstance(currencyCode)); }
        catch (RuntimeException e) { return null; }
    }
    public static Currency getInstance(Locale locale) {
        try { return new Currency(java.util.Currency.getInstance(locale)); }
        catch (RuntimeException e) { return null; }
    }
    public String getCurrencyCode() { return delegate.getCurrencyCode(); }
    public int getDefaultFractionDigits() { return delegate.getDefaultFractionDigits(); }
    public String getSymbol() { return delegate.getSymbol(); }
    public String getSymbol(Locale locale) { return delegate.getSymbol(locale); }
    public String getSymbol(ULocale locale) { return delegate.getSymbol(locale != null ? locale.toLocale() : Locale.getDefault()); }
    public String getName(ULocale locale, int nameStyle, boolean[] isChoiceFormat) {
        if (isChoiceFormat != null && isChoiceFormat.length > 0) isChoiceFormat[0] = false;
        if (nameStyle == 3) return getSymbol(locale);
        return delegate.getCurrencyCode();
    }
    public String getName(Locale locale, int nameStyle, boolean[] isChoiceFormat) {
        return getName(ULocale.forLocale(locale), nameStyle, isChoiceFormat);
    }
    public String getDisplayName() { return delegate.getCurrencyCode(); }
    public String getDisplayName(Locale locale) { return delegate.getCurrencyCode(); }
    public String getDisplayName(ULocale locale) { return delegate.getCurrencyCode(); }
    @Override public boolean equals(Object o) { return o instanceof Currency && delegate.equals(((Currency) o).delegate); }
    @Override public int hashCode() { return delegate.hashCode(); }
    @Override public String toString() { return delegate.toString(); }
}
