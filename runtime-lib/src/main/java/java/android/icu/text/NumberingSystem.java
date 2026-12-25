package android.icu.text;

import java.util.Locale;
import android.icu.util.ULocale;

/** android.icu.text.NumberingSystem (default latn). */
public class NumberingSystem {
    private final String name;
    private NumberingSystem(String name) { this.name = name; }
    public static NumberingSystem getInstance(ULocale locale) { return new NumberingSystem("latn"); }
    public static NumberingSystem getInstance(Locale locale) { return new NumberingSystem("latn"); }
    public static NumberingSystem getInstance() { return new NumberingSystem("latn"); }
    public static NumberingSystem getInstanceByName(String name) {
        if (name == null || name.isEmpty()) return null;
        if (name.equals("latn") || name.equals("arab") || name.equals("deva") || name.equals("hanidec")) return new NumberingSystem(name);
        return null;
    }
    public static String[] getAvailableNames() { return new String[] { "latn" }; }
    public String getName() { return name; }
    public int getRadix() { return 10; }
    public boolean isAlgorithmic() { return false; }
    public String[] getDigitStrings() { return new String[] {"0","1","2","3","4","5","6","7","8","9"}; }
}
