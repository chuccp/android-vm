package android.icu.text;

import java.text.AttributedCharacterIterator;
import java.text.FieldPosition;
import java.text.ParsePosition;
import java.util.Date;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import android.icu.util.Calendar;
import android.icu.util.TimeZone;
import android.icu.util.ULocale;

/** android.icu.text.DateFormat facade over java.text.DateFormat/SimpleDateFormat. */
public abstract class DateFormat extends java.text.Format {
    private static final long serialVersionUID = 1L;

    public static final int ERA_FIELD = 0;
    public static final int YEAR_FIELD = 1;
    public static final int MONTH_FIELD = 2;
    public static final int DATE_FIELD = 3;
    public static final int HOUR_OF_DAY1_FIELD = 4;
    public static final int HOUR_OF_DAY0_FIELD = 5;
    public static final int MINUTE_FIELD = 6;
    public static final int SECOND_FIELD = 7;
    public static final int MILLISECOND_FIELD = 8;
    public static final int DAY_OF_WEEK_FIELD = 9;
    public static final int DAY_OF_YEAR_FIELD = 10;
    public static final int DAY_OF_WEEK_IN_MONTH_FIELD = 11;
    public static final int WEEK_OF_YEAR_FIELD = 12;
    public static final int WEEK_OF_MONTH_FIELD = 13;
    public static final int AM_PM_FIELD = 14;
    public static final int HOUR1_FIELD = 15;
    public static final int HOUR0_FIELD = 16;
    public static final int TIMEZONE_FIELD = 17;

    public static final int FULL = 0;
    public static final int LONG = 1;
    public static final int MEDIUM = 2;
    public static final int SHORT = 3;
    public static final int DEFAULT = MEDIUM;

    protected java.text.DateFormat delegate;

    protected DateFormat() { this.delegate = java.text.DateFormat.getDateTimeInstance(MEDIUM, MEDIUM); }
    protected DateFormat(java.text.DateFormat delegate) {
        this.delegate = delegate != null ? delegate : java.text.DateFormat.getDateTimeInstance(MEDIUM, MEDIUM);
    }

    public static final class Field extends java.text.Format.Field {
        private static final long serialVersionUID = 1L;
        public static final Field ERA = new Field("era");
        public static final Field YEAR = new Field("year");
        public static final Field MONTH = new Field("month");
        public static final Field DAY_OF_MONTH = new Field("day of month");
        public static final Field DAY_OF_WEEK = new Field("day of week");
        public static final Field DAY_OF_YEAR = new Field("day of year");
        public static final Field DAY_OF_WEEK_IN_MONTH = new Field("day of week in month");
        public static final Field WEEK_OF_YEAR = new Field("week of year");
        public static final Field WEEK_OF_MONTH = new Field("week of month");
        public static final Field AM_PM = new Field("am/pm");
        public static final Field HOUR = new Field("hour");
        public static final Field HOUR0 = new Field("hour");
        public static final Field HOUR1 = new Field("hour");
        public static final Field HOUR_OF_DAY0 = new Field("hour of day");
        public static final Field HOUR_OF_DAY1 = new Field("hour of day");
        public static final Field MINUTE = new Field("minute");
        public static final Field SECOND = new Field("second");
        public static final Field MILLISECOND = new Field("millisecond");
        public static final Field TIME_ZONE = new Field("time zone");
        public static final Field DATE = DAY_OF_MONTH;
        public static final Field HOUR_OF_DAY = HOUR_OF_DAY0;
        public static final Field DAY_OF_MONTH0 = DAY_OF_MONTH;
        private Field(String name) { super(name); }
    }

    private static final Map<Object, Object> FIELD_MAP = new HashMap<>();

    private boolean lenient = true;
    private NumberFormat numberFormat;

    private static Locale jloc(ULocale l) { return l == null ? Locale.getDefault() : l.toLocale(); }
    private static int jstyle(int icuStyle) {
        switch (icuStyle) {
            case FULL: return java.text.DateFormat.FULL;
            case LONG: return java.text.DateFormat.LONG;
            case SHORT: return java.text.DateFormat.SHORT;
            default: return java.text.DateFormat.MEDIUM;
        }
    }

    public static DateFormat getInstance() { return new SimpleDateFormat(java.text.DateFormat.getDateTimeInstance(MEDIUM, MEDIUM)); }
    public static DateFormat getDateInstance() { return getDateInstance(DEFAULT, ULocale.getDefault()); }
    public static DateFormat getDateInstance(int style) { return getDateInstance(style, ULocale.getDefault()); }
    public static DateFormat getDateInstance(int style, ULocale locale) {
        return new SimpleDateFormat(java.text.DateFormat.getDateInstance(jstyle(style), jloc(locale)));
    }
    public static DateFormat getDateInstance(int style, Locale locale) {
        return new SimpleDateFormat(java.text.DateFormat.getDateInstance(jstyle(style), locale != null ? locale : Locale.getDefault()));
    }
    public static DateFormat getTimeInstance() { return getTimeInstance(DEFAULT, ULocale.getDefault()); }
    public static DateFormat getTimeInstance(int style) { return getTimeInstance(style, ULocale.getDefault()); }
    public static DateFormat getTimeInstance(int style, ULocale locale) {
        return new SimpleDateFormat(java.text.DateFormat.getTimeInstance(jstyle(style), jloc(locale)));
    }
    public static DateFormat getTimeInstance(int style, Locale locale) {
        return new SimpleDateFormat(java.text.DateFormat.getTimeInstance(jstyle(style), locale != null ? locale : Locale.getDefault()));
    }
    public static DateFormat getDateTimeInstance() { return getDateTimeInstance(DEFAULT, DEFAULT, ULocale.getDefault()); }
    public static DateFormat getDateTimeInstance(int dateStyle, int timeStyle) { return getDateTimeInstance(dateStyle, timeStyle, ULocale.getDefault()); }
    public static DateFormat getDateTimeInstance(int dateStyle, int timeStyle, ULocale locale) {
        return new SimpleDateFormat(java.text.DateFormat.getDateTimeInstance(jstyle(dateStyle), jstyle(timeStyle), jloc(locale)));
    }
    public static DateFormat getDateTimeInstance(int dateStyle, int timeStyle, Locale locale) {
        return new SimpleDateFormat(java.text.DateFormat.getDateTimeInstance(jstyle(dateStyle), jstyle(timeStyle), locale != null ? locale : Locale.getDefault()));
    }

    private static final Map<String, String> SKELETON = new HashMap<>();
    static {
        SKELETON.put("y", "y"); SKELETON.put("M", "M"); SKELETON.put("d", "d");
        SKELETON.put("E", "EEE"); SKELETON.put("H", "HH"); SKELETON.put("h", "h");
        SKELETON.put("m", "mm"); SKELETON.put("s", "ss"); SKELETON.put("S", "SSS");
        SKELETON.put("a", "a"); SKELETON.put("z", "z"); SKELETON.put("Z", "Z");
        SKELETON.put("G", "GG"); SKELETON.put("Q", "QQQ"); SKELETON.put("D", "D");
        SKELETON.put("w", "w"); SKELETON.put("T", "z");
    }

    static String skeletonToPattern(String skeleton) {
        if (skeleton == null) return "y/M/d";
        StringBuilder date = new StringBuilder();
        StringBuilder time = new StringBuilder();
        boolean lastDate = false, lastTime = false;
        for (int i = 0; i < skeleton.length(); i++) {
            char c = skeleton.charAt(i);
            String t = SKELETON.get(String.valueOf(c));
            if (t == null) continue;
            boolean isTime = "HMhmsSaTzZ".indexOf(c) >= 0;
            if (isTime) {
                if (time.length() > 0 && lastDate && time.length() > 0) time.append(' ');
                time.append(t);
                lastTime = true; lastDate = false;
            } else {
                if (date.length() > 0) date.append('/');
                date.append(t);
                lastDate = true; lastTime = false;
            }
        }
        if (date.length() == 0 && time.length() == 0) return "y/M/d";
        if (date.length() == 0) return time.toString();
        if (time.length() == 0) return date.toString();
        return date + " " + time;
    }

    public static DateFormat getPatternInstance(String skeleton, ULocale locale) {
        return new SimpleDateFormat(skeletonToPattern(skeleton), jloc(locale));
    }
    public static DateFormat getPatternInstance(String skeleton, Locale locale) {
        return new SimpleDateFormat(skeletonToPattern(skeleton), locale != null ? locale : Locale.getDefault());
    }
    public static DateFormat getPatternInstance(String skeleton, Calendar cal, ULocale locale) {
        DateFormat df = getPatternInstance(skeleton, locale);
        if (cal != null) df.setTimeZone(cal.getTimeZone());
        return df;
    }
    public static DateFormat getInstanceForSkeleton(String skeleton, Locale locale) {
        return getPatternInstance(skeleton, locale);
    }
    public static DateFormat getInstanceForSkeleton(String skeleton, ULocale locale) {
        return getPatternInstance(skeleton, locale);
    }
    public static DateFormat getInstanceForSkeleton(String skeleton) {
        return getPatternInstance(skeleton, ULocale.getDefault());
    }

    public String format(Date date) { return delegate.format(date); }
    public String format(java.util.Calendar cal) { return delegate.format(cal.getTime()); }
    @Override public StringBuffer format(Object obj, StringBuffer toAppendTo, FieldPosition pos) {
        return delegate.format(obj, toAppendTo, pos);
    }
    @Override public AttributedCharacterIterator formatToCharacterIterator(Object obj) {
        return IcuFormatting.remap(delegate.formatToCharacterIterator(obj), FIELD_MAP);
    }
    @Override public Object parseObject(String source, ParsePosition pos) { return delegate.parseObject(source, pos); }
    public Date parse(String text) throws java.text.ParseException { return delegate.parse(text); }
    public Date parse(String text, ParsePosition pos) { return (Date) delegate.parseObject(text, pos); }

    public Calendar getCalendar() {
        java.util.Calendar jc = java.util.Calendar.getInstance(java.util.TimeZone.getTimeZone(delegate.getTimeZone().getID()));
        jc.setTime(new Date());
        return new Calendar(jc);
    }
    public void setCalendar(Calendar newCalendar) {
        if (newCalendar != null) {
            delegate.setTimeZone(java.util.TimeZone.getTimeZone(newCalendar.getTimeZone().getID()));
        }
    }
    public void setTimeZone(TimeZone zone) {
        if (zone != null) delegate.setTimeZone(java.util.TimeZone.getTimeZone(zone.getID()));
    }
    public TimeZone getTimeZone() { return TimeZone.getTimeZone(delegate.getTimeZone().getID()); }
    public void setLenient(boolean lenient) {
        this.lenient = lenient;
        if (delegate instanceof java.text.SimpleDateFormat) ((java.text.SimpleDateFormat) delegate).setLenient(lenient);
    }
    public boolean isLenient() {
        if (delegate instanceof java.text.SimpleDateFormat) return ((java.text.SimpleDateFormat) delegate).isLenient();
        return lenient;
    }
    public void setNumberFormat(NumberFormat newNumberFormat) { this.numberFormat = newNumberFormat; }
    public NumberFormat getNumberFormat() {
        if (numberFormat == null) numberFormat = NumberFormat.getInstance();
        return numberFormat;
    }
    public Object clone() { return new SimpleDateFormat((java.text.DateFormat) delegate.clone()); }
}
