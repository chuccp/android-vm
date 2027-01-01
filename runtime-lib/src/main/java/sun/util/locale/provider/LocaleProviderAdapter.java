package sun.util.locale.provider;

import java.text.BreakIterator;
import java.text.CharacterIterator;
import java.text.CollationKey;
import java.text.Collator;
import java.text.DateFormatSymbols;
import java.text.DecimalFormat;
import java.text.DecimalFormatSymbols;
import java.text.NumberFormat;
import java.text.spi.BreakIteratorProvider;
import java.text.spi.CollatorProvider;
import java.text.spi.DateFormatSymbolsProvider;
import java.text.spi.DecimalFormatSymbolsProvider;
import java.text.spi.NumberFormatProvider;
import java.util.Locale;
import java.util.spi.LocaleServiceProvider;
import sun.text.spi.JavaTimeDateTimePatternProvider;

/** Minimal locale provider bridge for the VM runtime library. */
public abstract class LocaleProviderAdapter {
    private static final Adapter INSTANCE = new Adapter();

    public static LocaleProviderAdapter getAdapter(
            Class<? extends LocaleServiceProvider> providerClass, Locale locale) {
        return INSTANCE;
    }

    public static LocaleProviderAdapter forJRE() {
        return INSTANCE;
    }

    public static LocaleProviderAdapter getResourceBundleBased() {
        return INSTANCE;
    }

    public abstract DateFormatSymbolsProvider getDateFormatSymbolsProvider();
    public abstract DecimalFormatSymbolsProvider getDecimalFormatSymbolsProvider();
    public abstract NumberFormatProvider getNumberFormatProvider();
    public abstract CollatorProvider getCollatorProvider();
    public abstract BreakIteratorProvider getBreakIteratorProvider();
    public abstract JavaTimeDateTimePatternProvider getJavaTimeDateTimePatternProvider();
    public abstract LocaleResources getLocaleResources(Locale locale);
    public abstract LocaleData getLocaleData();

    private static final class Adapter extends LocaleProviderAdapter
            implements ResourceBundleBasedAdapter {
        private static final Locale[] AVAILABLE = new Locale[] {
            Locale.getDefault(), Locale.US, Locale.CHINA, Locale.ROOT
        };
        private final DateFormatSymbolsProvider dfs = new DateFormatSymbolsProvider() {
            @Override public DateFormatSymbols getInstance(Locale locale) {
                return new DateFormatSymbols(locale == null ? Locale.getDefault() : locale);
            }
            @Override public Locale[] getAvailableLocales() { return AVAILABLE; }
        };
        private final DecimalFormatSymbolsProvider decfs = new DecimalFormatSymbolsProvider() {
            @Override public DecimalFormatSymbols getInstance(Locale locale) {
                return new DecimalFormatSymbols(locale == null ? Locale.getDefault() : locale);
            }
            @Override public Locale[] getAvailableLocales() { return AVAILABLE; }
        };
        private final NumberFormatProvider nf = new NumberFormatProvider() {
            @Override public NumberFormat getCurrencyInstance(Locale locale) {
                return new DecimalFormat("\u00a4#,##0.00");
            }
            @Override public NumberFormat getIntegerInstance(Locale locale) {
                DecimalFormat f = new DecimalFormat("#,##0");
                f.setParseIntegerOnly(true);
                return f;
            }
            @Override public NumberFormat getNumberInstance(Locale locale) {
                return new DecimalFormat("#,##0.###");
            }
            @Override public NumberFormat getPercentInstance(Locale locale) {
                return new DecimalFormat("0%");
            }
            @Override public Locale[] getAvailableLocales() { return AVAILABLE; }
        };
        private final CollatorProvider coll = new CollatorProvider() {
            @Override public Collator getInstance(Locale locale) {
                return new SimpleCollator();
            }
            @Override public Locale[] getAvailableLocales() { return AVAILABLE; }
        };
        private final BreakIteratorProvider bi = new BreakIteratorProvider() {
            @Override public BreakIterator getWordInstance(Locale locale) { return new SimpleBreakIterator(1); }
            @Override public BreakIterator getLineInstance(Locale locale) { return new SimpleBreakIterator(2); }
            @Override public BreakIterator getCharacterInstance(Locale locale) { return new SimpleBreakIterator(0); }
            @Override public BreakIterator getSentenceInstance(Locale locale) { return new SimpleBreakIterator(3); }
            @Override public Locale[] getAvailableLocales() { return AVAILABLE; }
        };
        private final JavaTimeDateTimePatternProvider jtdp = new JavaTimeDateTimePatternProvider() {
            @Override public String getJavaTimeDateTimePattern(int timeStyle, int dateStyle,
                                                             String calendarType, Locale locale) {
                String date = dateStyle == 0 ? "EEEE, MMMM d, yyyy" : dateStyle == 1 ? "MMMM d, yyyy" : "M/d/yy";
                String time = timeStyle == 0 ? "h:mm:ss a" : timeStyle == 1 ? "h:mm:ss a" : "h:mm a";
                if (dateStyle < 0) return time;
                if (timeStyle < 0) return date;
                return date + " " + time;
            }
            @Override public Locale[] getAvailableLocales() { return AVAILABLE; }
        };
        private final LocaleData data = new LocaleData();
        @Override public DateFormatSymbolsProvider getDateFormatSymbolsProvider() { return dfs; }
        @Override public DecimalFormatSymbolsProvider getDecimalFormatSymbolsProvider() { return decfs; }
        @Override public NumberFormatProvider getNumberFormatProvider() { return nf; }
        @Override public CollatorProvider getCollatorProvider() { return coll; }
        @Override public BreakIteratorProvider getBreakIteratorProvider() { return bi; }
        @Override public JavaTimeDateTimePatternProvider getJavaTimeDateTimePatternProvider() { return jtdp; }
        @Override public LocaleResources getLocaleResources(Locale locale) { return new LocaleResources(locale); }
        @Override public LocaleData getLocaleData() { return data; }
    }

    private static final class SimpleCollator extends Collator {
        @Override public int compare(String source, String target) {
            return source == null ? (target == null ? 0 : -1)
                    : (target == null ? 1 : source.compareTo(target));
        }
        @Override public CollationKey getCollationKey(String source) {
            return new CollationKey(source) {
                @Override public int compareTo(CollationKey target) {
                    return getSourceString().compareTo(target.getSourceString());
                }
                @Override public byte[] toByteArray() {
                    return getSourceString().getBytes();
                }
            };
        }
        @Override public int hashCode() { return 1; }
    }

    private static final class SimpleBreakIterator extends BreakIterator {
        private final int mode; // 0 char, 1 word, 2 line, 3 sentence
        private java.text.CharacterIterator it;
        SimpleBreakIterator(int mode) { this.mode = mode; }
        private int length() { return it == null ? 0 : it.getEndIndex() - it.getBeginIndex(); }
        private int codePointAt(int pos) {
            if (it == null) return CharacterIterator.DONE;
            char c = it.setIndex(it.getBeginIndex() + pos);
            return c;
        }
        private int step(int pos, int dir) {
            String text = text();
            if (text == null || text.isEmpty()) return DONE;
            if (mode == 0) {
                int cp = 1;
                if (dir > 0 && pos < text.length()) {
                    cp = Character.isHighSurrogate(text.charAt(pos)) ? 2 : 1;
                } else if (dir < 0 && pos > 0) {
                    cp = (pos >= 2 && Character.isLowSurrogate(text.charAt(pos - 1))) ? 2 : 1;
                }
                return pos + dir * cp;
            }
            if (mode == 2) {
                if (dir > 0) {
                    int i = text.indexOf('\n', pos);
                    return i < 0 ? text.length() : i + 1;
                } else {
                    if (pos <= 0) return DONE;
                    int i = text.lastIndexOf('\n', pos - 2);
                    return i + 1;
                }
            }
            if (mode == 3) {
                int i = pos;
                if (dir > 0) {
                    while (i < text.length()) {
                        char c = text.charAt(i++);
                        if (c == '.' || c == '!' || c == '?' || c == '。' || c == '！' || c == '？') {
                            while (i < text.length() && Character.isWhitespace(text.charAt(i))) i++;
                            return i;
                        }
                    }
                    return text.length();
                }
                if (pos <= 0) return DONE;
                i = pos - 1;
                while (i > 0) {
                    char c = text.charAt(i);
                    if (c == '.' || c == '!' || c == '?' || c == '。' || c == '！' || c == '？') {
                        return i + 1;
                    }
                    i--;
                }
                return 0;
            }
            // word mode
            if (dir > 0) {
                int i = pos;
                boolean word = i < text.length() && isWordChar(text.charAt(i));
                while (i < text.length() && isWordChar(text.charAt(i)) == word) i++;
                return i;
            }
            if (pos <= 0) return DONE;
            int i = pos - 1;
            boolean word = isWordChar(text.charAt(i));
            while (i > 0 && isWordChar(text.charAt(i - 1)) == word) i--;
            return i;
        }
        private boolean isWordChar(char c) { return Character.isLetterOrDigit(c) || c == '_'; }
        private String text() {
            if (it == null || it.getEndIndex() <= it.getBeginIndex()) return "";
            StringBuilder sb = new StringBuilder();
            for (char c = it.setIndex(it.getBeginIndex()); c != CharacterIterator.DONE; c = it.next()) sb.append(c);
            return sb.toString();
        }
        @Override public int first() { return it == null || length() == 0 ? DONE : 0; }
        @Override public int last() { return it == null || length() == 0 ? DONE : length(); }
        @Override public int next(int n) {
            int p = currentIndex();
            for (int i = 0; i < n; i++) { int q = next(); if (q == DONE) return DONE; p = q; }
            return p;
        }
        private int currentIndex() { return it == null ? 0 : it.getIndex() - it.getBeginIndex(); }
        @Override public int next() {
            int p = currentIndex();
            if (length() == 0 || p >= length()) return DONE;
            int q = step(p, 1);
            if (it != null) it.setIndex(it.getBeginIndex() + Math.min(q, length()));
            return Math.min(q, length());
        }
        @Override public int previous() {
            int p = currentIndex();
            if (length() == 0 || p <= 0) return DONE;
            int q = step(p, -1);
            if (it != null) it.setIndex(it.getBeginIndex() + q);
            return q;
        }
        @Override public int following(int offset) {
            if (length() == 0) return DONE;
            if (offset < 0) return first();
            if (offset >= length()) return last();
            int i = offset + 1;
            while (i < length() && step(i, -1) > offset) i++;
            if (it != null) it.setIndex(it.getBeginIndex() + i);
            return i;
        }
        @Override public int current() { return length() == 0 ? DONE : currentIndex(); }
        @Override public java.text.CharacterIterator getText() { return it; }
        @Override public void setText(java.text.CharacterIterator newText) { it = newText; it.first(); }
    }
}
