package android.icu.text;

import java.util.Locale;
import android.icu.util.ULocale;

/** android.icu.text.DecimalFormatSymbols facade over java.text.DecimalFormatSymbols. */
public class DecimalFormatSymbols implements java.io.Serializable, Cloneable {
    final java.text.DecimalFormatSymbols delegate;

    public DecimalFormatSymbols() { this.delegate = java.text.DecimalFormatSymbols.getInstance(Locale.getDefault()); }
    public DecimalFormatSymbols(Locale locale) {
        this.delegate = java.text.DecimalFormatSymbols.getInstance(locale != null ? locale : Locale.getDefault());
    }
    public DecimalFormatSymbols(ULocale locale) {
        this.delegate = java.text.DecimalFormatSymbols.getInstance(locale != null ? locale.toLocale() : Locale.getDefault());
    }
    public DecimalFormatSymbols(java.text.DecimalFormatSymbols d) { this.delegate = d; }

    public static DecimalFormatSymbols getInstance() { return new DecimalFormatSymbols(); }
    public static DecimalFormatSymbols getInstance(Locale locale) { return new DecimalFormatSymbols(locale); }
    public static DecimalFormatSymbols getInstance(ULocale locale) { return new DecimalFormatSymbols(locale); }

    public String[] getDigitStrings() {
        return new String[] {"0","1","2","3","4","5","6","7","8","9"};
    }
    public char getPlusSign() { return '+'; }
    public char getMinusSign() { return delegate.getMinusSign(); }
    public char getZeroDigit() { return delegate.getZeroDigit(); }
    public char getDecimalSeparator() { return delegate.getDecimalSeparator(); }
    public char getGroupingSeparator() { return delegate.getGroupingSeparator(); }
    public void setCurrencySymbol(String symbol) { if (symbol != null) delegate.setCurrencySymbol(symbol); }
    public String getCurrencySymbol() { return delegate.getCurrencySymbol(); }
    public String getInternationalCurrencySymbol() { return delegate.getInternationalCurrencySymbol(); }
    public String getCurrencyCode() { String c = delegate.getInternationalCurrencySymbol(); return c == null || c.isEmpty() ? "USD" : c; }
    public void setInternationalCurrencySymbol(String code) { if (code != null) delegate.setInternationalCurrencySymbol(code); }
    public char getMonetaryDecimalSeparator() { return delegate.getMonetaryDecimalSeparator(); }
    public String getExponentSeparator() { return delegate.getExponentSeparator(); }
    public String getNaN() { return delegate.getNaN(); }
    public String getInfinity() { return delegate.getInfinity(); }
    public Object clone() {
        return new DecimalFormatSymbols((java.text.DecimalFormatSymbols) delegate.clone());
    }
    public boolean equals(Object o) {
        return o instanceof DecimalFormatSymbols && delegate.equals(((DecimalFormatSymbols) o).delegate);
    }
    public int hashCode() { return delegate.hashCode(); }
}
