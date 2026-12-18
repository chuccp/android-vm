package android.icu.util;

import java.util.Date;
import java.util.Locale;

/**
 * android.icu.util.TimeZone compatibility facade. Delegates all zone math to
 * the guest java.util.TimeZone implementation (same zone IDs and offsets).
 */
public class TimeZone implements java.io.Serializable, Cloneable {
    public static final int SHORT = 0;
    public static final int LONG = 1;
    public static final int GMT_ZERO = 0;
    public static final int UNKNOWN_ZONE_ID = 0;

    private java.util.TimeZone delegate;

    public TimeZone() { this.delegate = java.util.TimeZone.getDefault(); }

    private TimeZone(java.util.TimeZone zone) {
        this.delegate = zone != null ? zone : java.util.TimeZone.getTimeZone("GMT");
    }

    public static TimeZone getDefault() {
        return new TimeZone(java.util.TimeZone.getDefault());
    }

    public static void setDefault(TimeZone zone) {
        if (zone != null) java.util.TimeZone.setDefault(zone.delegate);
    }

    public static TimeZone getTimeZone(String id) {
        return new TimeZone(java.util.TimeZone.getTimeZone(id));
    }

    public static TimeZone getTimeZone(String id, int type) {
        return getTimeZone(id);
    }

    public static String[] getAvailableIDs() { return new String[] { "GMT", "UTC" }; }

    public static String[] getAvailableIDs(int rawOffset) { return new String[0]; }

    public static String getCanonicalID(String id) { return id; }

    public static String getCanonicalID(String id, boolean[] isSystemID) {
        if (isSystemID != null && isSystemID.length > 0) isSystemID[0] = true;
        return id;
    }

    public static int countEquivalentIDs(String id) { return 1; }

    public static String getEquivalentID(String id, int index) { return id; }

    public static String getTZDataVersion() { return "guest"; }

    public static void clearCache() {}

    public String getID() { return delegate.getID(); }

    public void setID(String id) {
        if (id != null) delegate = java.util.TimeZone.getTimeZone(id);
    }

    public int getRawOffset() { return delegate.getRawOffset(); }

    public void setRawOffset(int offsetMillis) { delegate.setRawOffset(offsetMillis); }

    public int getOffset(long date) { return delegate.getOffset(date); }

    public void getOffset(long date, boolean local, int[] offsets) {
        if (offsets != null && offsets.length >= 2) {
            offsets[0] = getOffset(date);
            offsets[1] = delegate.getDSTSavings();
        }
    }

    public int getOffset(int era, int year, int month, int day, int dayOfWeek,
            int milliseconds) {
        return getRawOffset();
    }

    public boolean inDaylightTime(Date date) { return delegate.inDaylightTime(date); }

    public boolean useDaylightTime() { return delegate.useDaylightTime(); }

    public int getDSTSavings() { return delegate.getDSTSavings(); }

    public boolean hasSameRules(TimeZone other) {
        return other != null && getRawOffset() == other.getRawOffset();
    }

    public String getDisplayName() { return delegate.getDisplayName(); }

    public String getDisplayName(boolean daylight, int style) {
        return delegate.getDisplayName(daylight, style == LONG ? 1 : 0);
    }

    public String getDisplayName(boolean daylight, int style, Locale locale) {
        return getDisplayName(daylight, style);
    }

    public String getDisplayName(Locale locale) { return getDisplayName(); }

    @Override public Object clone() { return new TimeZone((java.util.TimeZone) delegate.clone()); }

    @Override public boolean equals(Object other) {
        return other instanceof TimeZone && delegate.equals(((TimeZone) other).delegate);
    }

    @Override public int hashCode() { return delegate.hashCode(); }

    @Override public String toString() { return delegate.toString(); }
}
