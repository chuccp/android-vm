package android.icu.text;

import java.util.Locale;
import android.icu.util.ULocale;

/** android.icu.text.RuleBasedCollator facade over java.text.Collator. */
public class RuleBasedCollator extends Collator {
    private int strength = TERTIARY;
    private boolean caseLevel = false;
    private boolean numeric = false;
    private int decomposition = CANONICAL_DECOMPOSITION;

    public RuleBasedCollator(String rules) { super(); }
    public static Collator getInstance() { return new RuleBasedCollator(""); }
    public static Collator getInstance(ULocale locale) {
        return new RuleBasedCollator(java.text.Collator.getInstance(locale != null ? locale.toLocale() : Locale.getDefault()));
    }
    public static Collator getInstance(Locale locale) {
        return new RuleBasedCollator(java.text.Collator.getInstance(locale != null ? locale : Locale.getDefault()));
    }
    private RuleBasedCollator(java.text.Collator c) { super(c); }
    private RuleBasedCollator(String rules, boolean marker) { super(); }

    public static String[] getKeywordValuesForLocale(String key, ULocale locale, boolean commonlyUsed) {
        if ("co".equals(key) || "collation".equals(key)) return new String[] { "standard", "search" };
        return new String[0];
    }
    public static String[] getKeywordValues(String key) { return new String[0]; }
    public static String[] getKeywords() { return new String[] { "co", "kb", "kc", "ka", "kf", "kn", "kh" }; }
    public String getRules() { return ""; }
    public int getStrength() { return strength; }
    public void setStrength(int newStrength) { strength = newStrength; super.setStrength(newStrength); }
    public boolean isCaseLevel() { return caseLevel; }
    public void setCaseLevel(boolean flag) { caseLevel = flag; }
    public boolean isNumericCollation() { return numeric; }
    public void setNumericCollation(boolean flag) { numeric = flag; }
    public void setAlternateHandlingShifted(boolean shifted) {}
    public boolean isAlternateHandlingShifted() { return false; }
    public void setCaseFirstDefault() {}
    public void setLowerCaseFirst(boolean lowerFirst) {}
    public void setUpperCaseFirst(boolean upperFirst) {}
    public void setCaseFirst(int caseFirst) {}
    public int getDecomposition() { return decomposition; }
    public void setDecomposition(int mode) { decomposition = mode; super.setDecomposition(mode); }
    public void setMaxVariable(int group) {}
    public int getMaxVariable() { return 0; }
    public void setReorderCodes(int... order) {}
}
