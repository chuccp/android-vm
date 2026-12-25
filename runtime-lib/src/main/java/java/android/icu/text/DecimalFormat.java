package android.icu.text;

import android.icu.util.ULocale;

/** android.icu.text.DecimalFormat facade over java.text.DecimalFormat. */
public class DecimalFormat extends NumberFormat {
    private static final long serialVersionUID = 1L;

    private boolean significantDigitsUsed = false;
    private int minSignificantDigits = 1;
    private int maxSignificantDigits = 6;

    public DecimalFormat() { super(new java.text.DecimalFormat()); }
    public DecimalFormat(String pattern) { super(new java.text.DecimalFormat(pattern)); }
    public DecimalFormat(String pattern, DecimalFormatSymbols symbols) {
        super(new java.text.DecimalFormat(pattern, symbols != null ? symbols.delegate : java.text.DecimalFormatSymbols.getInstance()));
    }
    public DecimalFormat(String pattern, DecimalFormatSymbols symbols, ULocale locale) {
        this(pattern, symbols);
    }
    public DecimalFormat(String pattern, DecimalFormatSymbols symbols, java.util.Currency currency) {
        this(pattern, symbols);
        ((java.text.DecimalFormat) delegate).setCurrency(currency);
    }

    private java.text.DecimalFormat df() { return (java.text.DecimalFormat) delegate; }

    public DecimalFormatSymbols getDecimalFormatSymbols() {
        return new DecimalFormatSymbols(df().getDecimalFormatSymbols());
    }
    public void setDecimalFormatSymbols(DecimalFormatSymbols symbols) {
        if (symbols != null) df().setDecimalFormatSymbols(symbols.delegate);
    }
    public String toPattern() { return df().toPattern(); }
    public void applyPattern(String pattern) { df().applyPattern(pattern); }
    public String getPositivePrefix() { return df().getPositivePrefix(); }
    public void setPositivePrefix(String prefix) { if (prefix != null) df().setPositivePrefix(prefix); }
    public String getPositiveSuffix() { return df().getPositiveSuffix(); }
    public void setPositiveSuffix(String suffix) { if (suffix != null) df().setPositiveSuffix(suffix); }
    public String getNegativePrefix() { return df().getNegativePrefix(); }
    public void setNegativePrefix(String prefix) { if (prefix != null) df().setNegativePrefix(prefix); }
    public String getNegativeSuffix() { return df().getNegativeSuffix(); }
    public void setNegativeSuffix(String suffix) { if (suffix != null) df().setNegativeSuffix(suffix); }
    public void setSignificantDigitsUsed(boolean use) { significantDigitsUsed = use; }
    public boolean isSignificantDigitsUsed() { return significantDigitsUsed; }
    public void setMinimumSignificantDigits(int number) { minSignificantDigits = number; }
    public int getMinimumSignificantDigits() { return minSignificantDigits; }
    public void setMaximumSignificantDigits(int number) { maxSignificantDigits = number; }
    public int getMaximumSignificantDigits() { return maxSignificantDigits; }
    public void setMultiplier(int multiplier) { df().setMultiplier(multiplier); }
    public int getMultiplier() { return df().getMultiplier(); }
    public void setParseStrict(boolean strict) { df().setParseBigDecimal(strict); }
    public Object clone() { return new DecimalFormat(toPattern(), getDecimalFormatSymbols()); }
}
