package sun.util.locale.provider;

import java.util.Locale;
import java.util.Optional;
import java.util.TimeZone;

public final class TimeZoneNameUtility {
    private TimeZoneNameUtility() {}

    public static String[][] getZoneStrings(Locale locale) {
        Locale l = locale == null ? Locale.getDefault() : locale;
        String[] ids = TimeZone.getAvailableIDs();
        String[][] out = new String[ids.length][];
        for (int i = 0; i < ids.length; i++) {
            TimeZone tz = TimeZone.getTimeZone(ids[i]);
            out[i] = new String[] {
                ids[i],
                tz.getDisplayName(false, TimeZone.LONG, l),
                tz.getDisplayName(false, TimeZone.SHORT, l),
                tz.getDisplayName(true, TimeZone.LONG, l),
                tz.getDisplayName(true, TimeZone.SHORT, l)
            };
        }
        return out;
    }

    public static String[] retrieveDisplayNames(String id, Locale locale) {
        Locale l = locale == null ? Locale.getDefault() : locale;
        TimeZone tz = TimeZone.getTimeZone(id);
        String longStd = tz.getDisplayName(false, TimeZone.LONG, l);
        String shortStd = tz.getDisplayName(false, TimeZone.SHORT, l);
        String longDst = tz.getDisplayName(true, TimeZone.LONG, l);
        String shortDst = tz.getDisplayName(true, TimeZone.SHORT, l);
        return new String[] { longStd, shortStd, longStd, shortStd, longStd, shortStd, longStd };
    }

    public static String retrieveGenericDisplayName(String id, int style, Locale locale) {
        TimeZone tz = TimeZone.getTimeZone(id);
        return tz.getDisplayName(false, style, locale == null ? Locale.getDefault() : locale);
    }

    public static Optional<String> convertLDMLShortID(String shortId) {
        if (shortId == null || shortId.isEmpty()) return Optional.empty();
        return Optional.of(shortId);
    }
}
