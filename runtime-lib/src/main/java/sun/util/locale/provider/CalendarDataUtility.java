package sun.util.locale.provider;

import java.text.DateFormatSymbols;
import java.util.Calendar;
import java.util.LinkedHashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Locale calendar data helper matching the platform API surface expected by
 * date/time formatting code.  Values are derived from the locale's Calendar
 * so first-day/minimal-days rules stay consistent with java.util.Calendar.
 */
public final class CalendarDataUtility {
    public static final String FIRST_DAY_OF_WEEK = "firstDayOfWeek";
    public static final String MINIMAL_DAYS_IN_FIRST_WEEK = "minimalDaysInFirstWeek";

    private CalendarDataUtility() {}

    public static int retrieveFirstDayOfWeek(Locale locale) {
        return Calendar.getInstance(locale == null ? Locale.getDefault() : locale)
                .getFirstDayOfWeek();
    }

    public static int retrieveMinimalDaysInFirstWeek(Locale locale) {
        return Calendar.getInstance(locale == null ? Locale.getDefault() : locale)
                .getMinimalDaysInFirstWeek();
    }

    public static String retrieveFieldValueForRegion(Locale locale, int field) {
        if (field == Calendar.DAY_OF_WEEK) {
            return Integer.toString(retrieveFirstDayOfWeek(locale));
        }
        if (field == Calendar.DAY_OF_WEEK_IN_MONTH) {
            return Integer.toString(retrieveMinimalDaysInFirstWeek(locale));
        }
        return "";
    }

    public static String retrieveFieldValueForRegion(Locale locale, int field, String value) {
        String region = locale == null ? "" : locale.getCountry();
        String v = value == null ? "" : value;
        if (region.isEmpty() || v.isEmpty()) return v;
        return v;
    }

    public static Locale retrieveJavaTimeCountry(Locale locale, Locale javaTimeLocale) {
        return locale == null ? (javaTimeLocale == null ? Locale.getDefault() : javaTimeLocale) : locale;
    }

    public static Locale findRegionOverride(Locale locale) {
        return locale == null ? Locale.getDefault() : locale;
    }

    public static String retrieveJavaTimeFieldValueName(String calendarType, int field,
                                                        int style, int value, Locale locale) {
        Map<String, Integer> names = retrieveJavaTimeFieldValueNames(calendarType, field, style, locale);
        if (names != null) {
            for (Map.Entry<String, Integer> e : names.entrySet()) {
                if (e.getValue() != null && e.getValue() == value) return e.getKey();
            }
        }
        return null;
    }

    public static Map<String, Integer> retrieveJavaTimeFieldValueNames(String calendarType,
                                                                       int field, int style,
                                                                       Locale locale) {
        Locale l = locale == null ? Locale.getDefault() : locale;
        DateFormatSymbols dfs = DateFormatSymbols.getInstance(l);
        int index = style >= 3 ? 2 : (style == 2 ? 1 : 0); // narrow/short/wide buckets
        Map<String, Integer> out = new LinkedHashMap<>();
        switch (field) {
            case 0: { // ERA
                String[] eras = dfs.getEras();
                for (int i = 0; i < eras.length; i++) out.put(eras[i], i);
                return out;
            }
            case 2: { // YEAR -> proleptic numeric not textual
                return null;
            }
            case 7: { // DAY_OF_WEEK
                String[] wd = dfs.getWeekdays();
                String[] sw = dfs.getShortWeekdays();
                for (int i = 1; i < wd.length; i++) {
                    String n = index == 2 ? sw[i].substring(0, Math.min(1, sw[i].length()))
                                           : index == 1 ? sw[i] : wd[i];
                    out.put(n, i);
                }
                return out;
            }
            case 9: { // AM_PM
                String[] ampm = dfs.getAmPmStrings();
                for (int i = 0; i < ampm.length; i++) out.put(ampm[i], i);
                return out;
            }
            case 15: { // QUARTER_OF_YEAR
                out.put("Q1", 1); out.put("Q2", 2); out.put("Q3", 3); out.put("Q4", 4);
                return out;
            }
            case 16: { // MONTH_OF_YEAR
                String[] months = dfs.getMonths();
                String[] shortMonths = dfs.getShortMonths();
                for (int i = 0; i < 12 && i < months.length; i++) {
                    String n = index == 2 ? shortMonths[i].substring(0, Math.min(1, shortMonths[i].length()))
                                           : index == 1 ? shortMonths[i] : months[i];
                    out.put(n, i + 1);
                }
                return out;
            }
            default:
                return null;
        }
    }
}
