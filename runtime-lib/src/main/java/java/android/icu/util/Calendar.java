package android.icu.util;

import java.util.Date;
import java.util.Locale;

/** android.icu.util.Calendar facade over java.util.GregorianCalendar. */
public class Calendar {
    public static final int ERA = 0;
    public static final int YEAR = 1;
    public static final int MONTH = 2;
    public static final int WEEK_OF_YEAR = 3;
    public static final int WEEK_OF_MONTH = 4;
    public static final int DATE = 5;
    public static final int DAY_OF_MONTH = 5;
    public static final int DAY_OF_YEAR = 6;
    public static final int DAY_OF_WEEK = 7;
    public static final int DAY_OF_WEEK_IN_MONTH = 8;
    public static final int AM_PM = 9;
    public static final int HOUR = 10;
    public static final int HOUR_OF_DAY = 11;
    public static final int MINUTE = 12;
    public static final int SECOND = 13;
    public static final int MILLISECOND = 14;
    public static final int ZONE_OFFSET = 15;
    public static final int DST_OFFSET = 16;
    public static final int FIELD_COUNT = 17;
    public static final int JANUARY = 0;
    public static final int FEBRUARY = 1;
    public static final int MARCH = 2;
    public static final int APRIL = 3;
    public static final int MAY = 4;
    public static final int JUNE = 5;
    public static final int JULY = 6;
    public static final int AUGUST = 7;
    public static final int SEPTEMBER = 8;
    public static final int OCTOBER = 9;
    public static final int NOVEMBER = 10;
    public static final int DECEMBER = 11;
    public static final int SUNDAY = 1, MONDAY = 2, TUESDAY = 3, WEDNESDAY = 4, THURSDAY = 5, FRIDAY = 6, SATURDAY = 7;
    public static final int AM = 0;
    public static final int PM = 1;
    public static final int SHORT = 1, LONG = 2, NARROW = 3, ALL_STYLES = 0;
    public static final int DOW_LOCAL = 18, YEAR_WOY = 19, EXTENDED_YEAR = 20, JULIAN_DAY = 21, MILLISECONDS_IN_DAY = 22;

    protected java.util.Calendar delegate;

    protected Calendar() { this.delegate = new java.util.GregorianCalendar(); }
    public Calendar(java.util.Calendar delegate) {
        this.delegate = delegate != null ? delegate : new java.util.GregorianCalendar();
    }

    public java.util.Calendar javaCalendar() { return delegate; }

    public static Calendar getInstance() { return new Calendar(); }
    public static Calendar getInstance(ULocale locale) {
        Calendar c = new Calendar();
        if (locale != null) c.delegate = new java.util.GregorianCalendar(locale.toLocale());
        return c;
    }
    public static Calendar getInstance(Locale locale) {
        return new Calendar(new java.util.GregorianCalendar(locale != null ? locale : Locale.getDefault()));
    }
    public static Calendar getInstance(TimeZone zone) {
        Calendar c = new Calendar();
        c.delegate = new java.util.GregorianCalendar(java.util.TimeZone.getTimeZone(zone != null ? zone.getID() : "GMT"));
        return c;
    }
    public static Calendar getInstance(TimeZone zone, ULocale locale) {
        Calendar c = new Calendar();
        java.util.TimeZone z = java.util.TimeZone.getTimeZone(zone != null ? zone.getID() : "GMT");
        c.delegate = locale != null ? new java.util.GregorianCalendar(z, locale.toLocale()) : new java.util.GregorianCalendar(z);
        return c;
    }

    public static String[] getKeywordValuesForLocale(String key, ULocale locale, boolean commonlyUsed) {
        if ("calendar".equals(key) || "ca".equals(key)) return new String[] { "gregorian" };
        if ("numbers".equals(key) || "nu".equals(key)) return new String[] { "latn" };
        if ("collation".equals(key) || "co".equals(key)) return new String[] { "standard" };
        return new String[0];
    }

    public String getType() { return "gregorian"; }
    public TimeZone getTimeZone() { return TimeZone.getTimeZone(delegate.getTimeZone().getID()); }
    public void setTimeZone(TimeZone zone) {
        if (zone != null) delegate.setTimeZone(java.util.TimeZone.getTimeZone(zone.getID()));
    }
    public int get(int field) { return delegate.get(mapField(field)); }
    public void set(int field, int value) { delegate.set(mapField(field), value); }
    public void set(int year, int month, int date) { delegate.set(year, month, date); }
    public void set(int year, int month, int date, int hour, int minute, int second) {
        delegate.set(year, month, date, hour, minute, second);
    }
    public void set(int year, int month, int date, int hour, int minute, int second, int ms) {
        delegate.set(year, month, date, hour, minute, second); delegate.set(java.util.Calendar.MILLISECOND, ms);
    }
    public void add(int field, int amount) { delegate.add(mapField(field), amount); }
    public void roll(int field, int amount) {
        if (field == MONTH) {
            int year = delegate.get(java.util.Calendar.YEAR);
            int month = delegate.get(java.util.Calendar.MONTH) + amount;
            year += month / 12;
            month %= 12;
            if (month < 0) { month += 12; year -= 1; }
            delegate.set(year, month, delegate.get(java.util.Calendar.DATE));
        } else {
            delegate.add(mapField(field), amount);
        }
    }
    public long getTimeInMillis() { return delegate.getTimeInMillis(); }
    public void setTimeInMillis(long millis) { delegate.setTimeInMillis(millis); }
    public Date getTime() { return delegate.getTime(); }
    public void setTime(Date date) { delegate.setTime(date); }
    public int getActualMinimum(int field) { return delegate.getActualMinimum(mapField(field)); }
    public int getActualMaximum(int field) { return delegate.getActualMaximum(mapField(field)); }
    public int getMaximum(int field) { return delegate.getMaximum(mapField(field)); }
    public int getMinimum(int field) { return delegate.getMinimum(mapField(field)); }
    public int getLeastMaximum(int field) { return delegate.getLeastMaximum(mapField(field)); }
    public int getGreatestMinimum(int field) { return delegate.getGreatestMinimum(mapField(field)); }
    public void clear() { delegate.clear(); }
    public void clear(int field) { delegate.clear(mapField(field)); }
    public boolean isLenient() { return delegate.isLenient(); }
    public void setLenient(boolean lenient) { delegate.setLenient(lenient); }

    private static int mapField(int icuField) {
        if (icuField == DAY_OF_MONTH) return java.util.Calendar.DAY_OF_MONTH;
        if (icuField == DAY_OF_WEEK) return java.util.Calendar.DAY_OF_WEEK;
        if (icuField == HOUR_OF_DAY) return java.util.Calendar.HOUR_OF_DAY;
        if (icuField == DATE) return java.util.Calendar.DATE;
        return icuField;
    }
}
