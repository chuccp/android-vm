package android.text.format;

/**
 * Guest 侧 android.text.format.Time（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Time {

    public static final int EPOCH_JULIAN_DAY = 2440588;
    public static final int FRIDAY = 5;
    public static final int HOUR = 3;
    public static final int MINUTE = 2;
    public static final int MONDAY = 1;
    public static final int MONDAY_BEFORE_JULIAN_EPOCH = 2440585;
    public static final int MONTH = 5;
    public static final int MONTH_DAY = 4;
    public static final int SATURDAY = 6;
    public static final int SECOND = 1;
    public static final int SUNDAY = 0;
    public static final int THURSDAY = 4;
    public static final java.lang.String TIMEZONE_UTC = "UTC";
    public static final int TUESDAY = 2;
    public static final int WEDNESDAY = 3;
    public static final int WEEK_DAY = 7;
    public static final int WEEK_NUM = 9;
    public static final int YEAR = 6;
    public static final int YEAR_DAY = 8;
    public boolean allDay = false;
    public long gmtoff = 0L;
    public int hour = 0;
    public int isDst = 0;
    public int minute = 0;
    public int month = 0;
    public int monthDay = 0;
    public int second = 0;
    public java.lang.String timezone = null;
    public int weekDay = 0;
    public int year = 0;
    public int yearDay = 0;

    public Time() {
    }

    public Time(java.lang.String a0) {
    }

    public Time(android.text.format.Time a0) {
    }

    public long normalize(boolean a0) {
        return 0L;
    }

    public void switchTimezone(java.lang.String a0) {
    }

    public int getActualMaximum(int a0) {
        return 0;
    }

    public void clear(java.lang.String a0) {
    }

    public static int compare(android.text.format.Time a0, android.text.format.Time a1) {
        return 0;
    }

    public java.lang.String format(java.lang.String a0) {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public boolean parse(java.lang.String a0) {
        return false;
    }

    public boolean parse3339(java.lang.String a0) {
        return false;
    }

    public static java.lang.String getCurrentTimezone() {
        return null;
    }

    public void setToNow() {
    }

    public long toMillis(boolean a0) {
        return 0L;
    }

    public void set(long a0) {
    }

    public java.lang.String format2445() {
        return null;
    }

    public void set(android.text.format.Time a0) {
    }

    public void set(int a0, int a1, int a2, int a3, int a4, int a5) {
    }

    public void set(int a0, int a1, int a2) {
    }

    public boolean before(android.text.format.Time a0) {
        return false;
    }

    public boolean after(android.text.format.Time a0) {
        return false;
    }

    public int getWeekNumber() {
        return 0;
    }

    public java.lang.String format3339(boolean a0) {
        return null;
    }

    public static boolean isEpoch(android.text.format.Time a0) {
        return false;
    }

    public static int getJulianDay(long a0, long a1) {
        return 0;
    }

    public long setJulianDay(int a0) {
        return 0L;
    }

    public static int getWeeksSinceEpochFromJulianDay(int a0, int a1) {
        return 0;
    }

    public static int getJulianMondayFromWeeksSinceEpoch(int a0) {
        return 0;
    }
}
