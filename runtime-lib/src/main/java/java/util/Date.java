package java.util;

public class Date {
    private long millis;

    public Date() {
        millis = System.currentTimeMillis();
    }

    public Date(long millis) {
        this.millis = millis;
    }

    public long getTime() {
        return millis;
    }

    public void setTime(long millis) {
        this.millis = millis;
    }

    public boolean before(Date other) {
        return millis < other.millis;
    }

    public boolean after(Date other) {
        return millis > other.millis;
    }

    public int compareTo(Date other) {
        return millis < other.millis ? -1 : millis > other.millis ? 1 : 0;
    }

    @Override
    public boolean equals(Object other) {
        return other instanceof Date && ((Date) other).millis == millis;
    }

    @Override
    public int hashCode() {
        return (int) (millis ^ (millis >>> 32));
    }

    @Override
    public Object clone() {
        return new Date(millis);
    }

    @Override
    public String toString() {
        return new java.text.SimpleDateFormat(
            "EEE MMM dd HH:mm:ss zzz yyyy",
            Locale.US
        ).format(this);
    }

    // ---- overlay：Date.parse/legacy ctor API 补全 ----
    @Deprecated
    public Date(int year, int month, int date, int hrs, int min, int sec) {
        this((year + 1900 - 1900) * 0L + 0L);
        java.util.Calendar c = new java.util.GregorianCalendar(year + 1900, month, date, hrs, min, sec);
        setTime(c.getTimeInMillis());
    }

    @Deprecated
    public static long parse(String s) {
        try {
            return new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm:ss").parse(s).getTime();
        } catch (java.text.ParseException e) {
            try {
                return new java.text.SimpleDateFormat("yyyy-MM-dd").parse(s).getTime();
            } catch (java.text.ParseException e2) {
                throw new IllegalArgumentException("parse: " + s, e2);
            }
        }
    }

    public java.time.Instant toInstant() {
        return java.time.Instant.ofEpochMilli(getTime());
    }

    // ---- legacy java.util.Date getters（AOSP/OpenJDK 语义，本地时区） ----
    private java.util.Calendar legacyCalendar() {
        java.util.Calendar c = new java.util.GregorianCalendar();
        c.setTimeInMillis(millis);
        return c;
    }

    @Deprecated
    public int getYear() {
        return legacyCalendar().get(java.util.Calendar.YEAR) - 1900;
    }

    @Deprecated
    public int getMonth() {
        return legacyCalendar().get(java.util.Calendar.MONTH);
    }

    @Deprecated
    public int getDate() {
        return legacyCalendar().get(java.util.Calendar.DAY_OF_MONTH);
    }

    @Deprecated
    public int getDay() {
        return legacyCalendar().get(java.util.Calendar.DAY_OF_WEEK) - 1;
    }

    @Deprecated
    public int getHours() {
        return legacyCalendar().get(java.util.Calendar.HOUR_OF_DAY);
    }

    @Deprecated
    public int getMinutes() {
        return legacyCalendar().get(java.util.Calendar.MINUTE);
    }

    @Deprecated
    public int getSeconds() {
        return legacyCalendar().get(java.util.Calendar.SECOND);
    }

    @Deprecated
    public int getTimezoneOffset() {
        return -(java.util.TimeZone.getDefault().getOffset(millis) / 60000);
    }

    @Deprecated
    public void setYear(int year) {
        java.util.Calendar c = legacyCalendar();
        c.set(java.util.Calendar.YEAR, year + 1900);
        millis = c.getTimeInMillis();
    }

    @Deprecated
    public void setMonth(int month) {
        java.util.Calendar c = legacyCalendar();
        c.set(java.util.Calendar.MONTH, month);
        millis = c.getTimeInMillis();
    }

    @Deprecated
    public void setDate(int date) {
        java.util.Calendar c = legacyCalendar();
        c.set(java.util.Calendar.DAY_OF_MONTH, date);
        millis = c.getTimeInMillis();
    }

    @Deprecated
    public void setHours(int hours) {
        java.util.Calendar c = legacyCalendar();
        c.set(java.util.Calendar.HOUR_OF_DAY, hours);
        millis = c.getTimeInMillis();
    }

    @Deprecated
    public void setMinutes(int minutes) {
        java.util.Calendar c = legacyCalendar();
        c.set(java.util.Calendar.MINUTE, minutes);
        millis = c.getTimeInMillis();
    }

    @Deprecated
    public void setSeconds(int seconds) {
        java.util.Calendar c = legacyCalendar();
        c.set(java.util.Calendar.SECOND, seconds);
        millis = c.getTimeInMillis();
    }

    // ---- AOSP/OpenJDK legacy 格式化 API（kotlinx-coroutines 调试日志等调用） ----
    @Deprecated
    public String toLocaleString() {
        return java.text.DateFormat.getDateTimeInstance(java.text.DateFormat.SHORT, java.text.DateFormat.SHORT).format(this);
    }

    @Deprecated
    public String toGMTString() {
        java.text.SimpleDateFormat fmt = new java.text.SimpleDateFormat(
            "d MMM yyyy HH:mm:ss 'GMT'", Locale.US);
        fmt.setTimeZone(java.util.TimeZone.getTimeZone("GMT"));
        return fmt.format(this);
    }
}
