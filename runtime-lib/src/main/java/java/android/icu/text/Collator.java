package android.icu.text;

import java.util.Locale;
import android.icu.util.ULocale;

/** android.icu.text.Collator facade over java.text.Collator. */
public class Collator implements java.util.Comparator<Object>, Cloneable {
    public static final int PRIMARY = 0;
    public static final int SECONDARY = 1;
    public static final int TERTIARY = 2;
    public static final int QUATERNARY = 3;
    public static final int IDENTICAL = 4;
    public static final int DEFAULT_STRENGTH = TERTIARY;
    public static final int NO_DECOMPOSITION = 16;
    public static final int CANONICAL_DECOMPOSITION = 17;
    public static final int FULL_DECOMPOSITION = 18;
    public static final int OFF = 0;
    public static final int ON = 1;
    public static final int SHIFTED = 2;
    public static final int LOWER_FIRST = 24;
    public static final int UPPER_FIRST = 25;

    protected java.text.Collator delegate;

    protected Collator() { this.delegate = java.text.Collator.getInstance(); }
    protected Collator(java.text.Collator delegate) {
        this.delegate = delegate != null ? delegate : java.text.Collator.getInstance();
    }

    public static Collator getInstance() { return new Collator(); }
    public static Collator getInstance(ULocale locale) {
        return new Collator(java.text.Collator.getInstance(locale != null ? locale.toLocale() : Locale.getDefault()));
    }
    public static Collator getInstance(Locale locale) {
        return new Collator(java.text.Collator.getInstance(locale != null ? locale : Locale.getDefault()));
    }
    public static Locale[] getAvailableLocales() { return java.text.Collator.getAvailableLocales(); }
    public static ULocale[] getAvailableULocales() {
        Locale[] ls = java.text.Collator.getAvailableLocales();
        ULocale[] out = new ULocale[ls.length];
        for (int i = 0; i < ls.length; i++) out[i] = ULocale.forLocale(ls[i]);
        return out;
    }

    public int compare(String source, String target) { return delegate.compare(source, target); }
    @Override public int compare(Object o1, Object o2) { return delegate.compare(o1, o2); }
    public int getStrength() { return delegate.getStrength(); }
    public void setStrength(int newStrength) { delegate.setStrength(newStrength); }
    public int getDecomposition() { return delegate.getDecomposition(); }
    public void setDecomposition(int decompositionMode) { delegate.setDecomposition(decompositionMode); }
    public Object clone() { return new Collator((java.text.Collator) delegate.clone()); }
}
