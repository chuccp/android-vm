package android.icu.lang;

import java.util.Locale;
import android.icu.util.ULocale;

/** android.icu.lang.UCharacter facade over java.lang.String case conversion. */
public final class UCharacter {
    private UCharacter() {}
    public static String toLowerCase(ULocale locale, String str) {
        return str == null ? null : str.toLowerCase(locale != null ? locale.toLocale() : Locale.getDefault());
    }
    public static String toUpperCase(ULocale locale, String str) {
        return str == null ? null : str.toUpperCase(locale != null ? locale.toLocale() : Locale.getDefault());
    }
    public static String toLowerCase(Locale locale, String str) {
        return str == null ? null : str.toLowerCase(locale != null ? locale : Locale.getDefault());
    }
    public static String toUpperCase(Locale locale, String str) {
        return str == null ? null : str.toUpperCase(locale != null ? locale : Locale.getDefault());
    }
    public static String toLowerCase(String str) { return str == null ? null : str.toLowerCase(Locale.ROOT); }
    public static String toUpperCase(String str) { return str == null ? null : str.toUpperCase(Locale.ROOT); }
    public static int toLowerCase(int codePoint) { return Character.toLowerCase(codePoint); }
    public static int toUpperCase(int codePoint) { return Character.toUpperCase(codePoint); }
}
