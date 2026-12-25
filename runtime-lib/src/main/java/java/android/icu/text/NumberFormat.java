package android.icu.text;

import java.text.AttributedCharacterIterator;
import java.text.FieldPosition;
import java.text.ParsePosition;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import android.icu.util.Currency;
import android.icu.util.ULocale;

/** android.icu.text.NumberFormat facade over java.text.NumberFormat. */
public class NumberFormat extends java.text.Format {
    private static final long serialVersionUID = 1L;

    public static final int INTEGER_FIELD = 0;
    public static final int FRACTION_FIELD = 1;
    public static final int NUMBERSTYLE = 0;
    public static final int CURRENCYSTYLE = 1;
    public static final int PERCENTSTYLE = 2;
    public static final int SCIENTIFICSTYLE = 3;
    public static final int INTEGERSTYLE = 4;
    public static final int ISOCURRENCYSTYLE = 5;
    public static final int PLURALCURRENCYSTYLE = 6;
    public static final int ACCOUNTINGCURRENCYSTYLE = 7;
    public static final int CASHCURRENCYSTYLE = 8;
    public static final int STANDARDCURRENCYSTYLE = 9;

    protected java.text.NumberFormat delegate;

    protected NumberFormat() { this.delegate = java.text.NumberFormat.getNumberInstance(); }
    protected NumberFormat(java.text.NumberFormat delegate) {
        this.delegate = delegate != null ? delegate : java.text.NumberFormat.getNumberInstance();
    }

    public static final class Field extends java.text.Format.Field {
        private static final long serialVersionUID = 1L;
        public static final Field INTEGER = new Field("integer");
        public static final Field FRACTION = new Field("fraction");
        public static final Field EXPONENT = new Field("exponent");
        public static final Field EXPONENT_SIGN = new Field("exponent sign");
        public static final Field EXPONENT_SYMBOL = new Field("exponent symbol");
        public static final Field DECIMAL_SEPARATOR = new Field("decimal separator");
        public static final Field GROUPING_SEPARATOR = new Field("grouping separator");
        public static final Field PERCENT = new Field("percent");
        public static final Field PERMILLE = new Field("permille");
        public static final Field CURRENCY = new Field("currency");
        public static final Field SIGN = new Field("sign");
        private Field(String name) { super(name); }
    }

    private static final Map<Object, Object> FIELD_MAP = new HashMap<>();
    static {
        FIELD_MAP.put(java.text.NumberFormat.Field.INTEGER, Field.INTEGER);
        FIELD_MAP.put(java.text.NumberFormat.Field.FRACTION, Field.FRACTION);
        FIELD_MAP.put(java.text.NumberFormat.Field.EXPONENT, Field.EXPONENT);
        FIELD_MAP.put(java.text.NumberFormat.Field.EXPONENT_SIGN, Field.EXPONENT_SIGN);
        FIELD_MAP.put(java.text.NumberFormat.Field.EXPONENT_SYMBOL, Field.EXPONENT_SYMBOL);
        FIELD_MAP.put(java.text.NumberFormat.Field.DECIMAL_SEPARATOR, Field.DECIMAL_SEPARATOR);
        FIELD_MAP.put(java.text.NumberFormat.Field.GROUPING_SEPARATOR, Field.GROUPING_SEPARATOR);
        FIELD_MAP.put(java.text.NumberFormat.Field.PERCENT, Field.PERCENT);
        FIELD_MAP.put(java.text.NumberFormat.Field.PERMILLE, Field.PERMILLE);
        FIELD_MAP.put(java.text.NumberFormat.Field.CURRENCY, Field.CURRENCY);
        FIELD_MAP.put(java.text.NumberFormat.Field.SIGN, Field.SIGN);
    }

    private static Locale jloc(ULocale l) { return l == null ? Locale.getDefault() : l.toLocale(); }

    public static NumberFormat getInstance() { return new NumberFormat(); }
    public static NumberFormat getInstance(ULocale locale) {
        return new NumberFormat(java.text.NumberFormat.getNumberInstance(jloc(locale)));
    }
    public static NumberFormat getInstance(Locale locale) {
        return new NumberFormat(java.text.NumberFormat.getNumberInstance(locale != null ? locale : Locale.getDefault()));
    }
    public static NumberFormat getInstance(ULocale locale, int style) {
        return new NumberFormat(create(jloc(locale), style));
    }
    public static NumberFormat getInstance(Locale locale, int style) {
        return new NumberFormat(create(locale != null ? locale : Locale.getDefault(), style));
    }
    public static NumberFormat getNumberInstance() { return getInstance(); }
    public static NumberFormat getNumberInstance(ULocale locale) { return getInstance(locale); }
    public static NumberFormat getNumberInstance(Locale locale) { return getInstance(locale); }
    public static NumberFormat getIntegerInstance() { return getInstance(ULocale.getDefault(), INTEGERSTYLE); }
    public static NumberFormat getIntegerInstance(ULocale locale) { return getInstance(locale, INTEGERSTYLE); }
    public static NumberFormat getIntegerInstance(Locale locale) { return getInstance(locale, INTEGERSTYLE); }
    public static NumberFormat getCurrencyInstance() { return getInstance(ULocale.getDefault(), CURRENCYSTYLE); }
    public static NumberFormat getCurrencyInstance(ULocale locale) { return getInstance(locale, CURRENCYSTYLE); }
    public static NumberFormat getCurrencyInstance(Locale locale) { return getInstance(locale, CURRENCYSTYLE); }
    public static NumberFormat getPercentInstance() { return getInstance(ULocale.getDefault(), PERCENTSTYLE); }
    public static NumberFormat getPercentInstance(ULocale locale) { return getInstance(locale, PERCENTSTYLE); }
    public static NumberFormat getPercentInstance(Locale locale) { return getInstance(locale, PERCENTSTYLE); }

    private static java.text.NumberFormat create(Locale locale, int style) {
        switch (style) {
            case CURRENCYSTYLE:
            case ISOCURRENCYSTYLE:
            case PLURALCURRENCYSTYLE:
            case ACCOUNTINGCURRENCYSTYLE:
            case CASHCURRENCYSTYLE:
            case STANDARDCURRENCYSTYLE:
                return java.text.NumberFormat.getCurrencyInstance(locale);
            case PERCENTSTYLE:
                return java.text.NumberFormat.getPercentInstance(locale);
            case INTEGERSTYLE:
                java.text.NumberFormat f = java.text.NumberFormat.getIntegerInstance(locale);
                f.setGroupingUsed(false);
                return f;
            default:
                return java.text.NumberFormat.getNumberInstance(locale);
        }
    }

    public String format(double number) { return delegate.format(number); }
    public String format(long number) { return delegate.format(number); }
    @Override public StringBuffer format(Object number, StringBuffer toAppendTo, FieldPosition pos) {
        return delegate.format(number, toAppendTo, pos);
    }
    @Override public AttributedCharacterIterator formatToCharacterIterator(Object obj) {
        return IcuFormatting.remap(delegate.formatToCharacterIterator(obj), FIELD_MAP);
    }
    @Override public Object parseObject(String source, ParsePosition pos) { return delegate.parseObject(source, pos); }
    public Number parse(String source) throws java.text.ParseException { return delegate.parse(source); }
    public Number parse(String source, ParsePosition pos) { return delegate.parse(source, pos); }

    public void setGroupingUsed(boolean value) { delegate.setGroupingUsed(value); }
    public boolean isGroupingUsed() { return delegate.isGroupingUsed(); }
    public void setMaximumFractionDigits(int value) { delegate.setMaximumFractionDigits(value); }
    public int getMaximumFractionDigits() { return delegate.getMaximumFractionDigits(); }
    public void setMinimumFractionDigits(int value) { delegate.setMinimumFractionDigits(value); }
    public int getMinimumFractionDigits() { return delegate.getMinimumFractionDigits(); }
    public void setMaximumIntegerDigits(int value) { delegate.setMaximumIntegerDigits(value); }
    public int getMaximumIntegerDigits() { return delegate.getMaximumIntegerDigits(); }
    public void setMinimumIntegerDigits(int value) { delegate.setMinimumIntegerDigits(value); }
    public int getMinimumIntegerDigits() { return delegate.getMinimumIntegerDigits(); }
    public void setParseIntegerOnly(boolean value) { delegate.setParseIntegerOnly(value); }
    public boolean isParseIntegerOnly() { return delegate.isParseIntegerOnly(); }
    public void setRoundingMode(int mode) {
        java.math.RoundingMode rm;
        try { rm = java.math.RoundingMode.valueOf(mode); }
        catch (RuntimeException e) { return; }
        delegate.setRoundingMode(rm);
    }
    public int getRoundingMode() { return delegate.getRoundingMode().ordinal(); }
    public void setCurrency(Currency currency) {
        if (currency != null) delegate.setCurrency(java.util.Currency.getInstance(currency.getCurrencyCode()));
    }
    public Currency getCurrency() {
        java.util.Currency c = delegate.getCurrency();
        return c == null ? null : Currency.getInstance(c.getCurrencyCode());
    }
    public void setCurrency(android.icu.util.Currency currency, boolean unused) { setCurrency(currency); }
    public void setDecimalSeparatorAlwaysShown(boolean value) {
        if (delegate instanceof java.text.DecimalFormat) ((java.text.DecimalFormat) delegate).setDecimalSeparatorAlwaysShown(value);
    }
    public boolean isDecimalSeparatorAlwaysShown() {
        return delegate instanceof java.text.DecimalFormat && ((java.text.DecimalFormat) delegate).isDecimalSeparatorAlwaysShown();
    }
    @Override public Object clone() { return new NumberFormat((java.text.NumberFormat) delegate.clone()); }
}
