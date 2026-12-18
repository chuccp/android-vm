package android.text.format;

import android.content.Context;

import java.util.Calendar;
import java.util.Date;
import java.util.TimeZone;

/** Standard Android DateUtils formatting helpers. */
public class DateUtils {
    public static final long SECOND_IN_MILLIS = 1000L;
    public static final long MINUTE_IN_MILLIS = SECOND_IN_MILLIS * 60L;
    public static final long HOUR_IN_MILLIS = MINUTE_IN_MILLIS * 60L;
    public static final long DAY_IN_MILLIS = HOUR_IN_MILLIS * 24L;
    public static final long WEEK_IN_MILLIS = DAY_IN_MILLIS * 7L;
    public static final long YEAR_IN_MILLIS = WEEK_IN_MILLIS * 52L;

    public static final int FORMAT_SHOW_TIME = 0x00001;
    public static final int FORMAT_SHOW_DATE = 0x00010;
    public static final int FORMAT_NO_MONTH_DAY = 0x00020;
    public static final int FORMAT_12HOUR = 0x00040;
    public static final int FORMAT_24HOUR = 0x00080;
    public static final int FORMAT_CAP_AMPM = 0x00100;
    public static final int FORMAT_NO_NOON = 0x00200;
    public static final int FORMAT_CAP_NOON = 0x00400;
    public static final int FORMAT_NO_MIDNIGHT = 0x00800;
    public static final int FORMAT_CAP_MIDNIGHT = 0x01000;
    public static final int FORMAT_UTC = 0x02000;
    public static final int FORMAT_ABBREV_TIME = 0x04000;
    public static final int FORMAT_ABBREV_DATE = 0x08000;
    public static final int FORMAT_ABBREV_MONTH = 0x10000;
    public static final int FORMAT_NUMERIC_DATE = 0x20000;
    public static final int FORMAT_ABBREV_RELATIVE = 0x40000;
    public static final int FORMAT_ABBREV_ALL = FORMAT_ABBREV_DATE | FORMAT_ABBREV_TIME
            | FORMAT_ABBREV_MONTH | FORMAT_ABBREV_RELATIVE | 0x80000;
    public static final int FORMAT_SHOW_YEAR = 0x40000000;
    public static final int FORMAT_NO_YEAR = 0x0;
    public static final int FORMAT_SHOW_WEEKDAY = 0x0008;
    public static final int FORMAT_ABBREV_WEEKDAY = 0x8000;

    public static final long LENGTH_SHORT = 0L;
    public static final long LENGTH_MEDIUM = 1L;
    public static final long LENGTH_LONG = 2L;
    public static final long LENGTH_SHORTER = 3L;
    public static final long LENGTH_SHORTEST = 4L;

    public static CharSequence getRelativeTimeSpanString(long time, long now, long minResolution) {
        return getRelativeTimeSpanString(time, now, minResolution, FORMAT_ABBREV_RELATIVE);
    }

    public static CharSequence getRelativeTimeSpanString(long time, long now, long minResolution,
            int flags) {
        long delta = Math.abs(now - time);
        if (delta < MINUTE_IN_MILLIS) return "刚刚";
        if (delta < HOUR_IN_MILLIS) return (delta / MINUTE_IN_MILLIS) + " 分钟前";
        if (delta < DAY_IN_MILLIS) return (delta / HOUR_IN_MILLIS) + " 小时前";
        if (delta < WEEK_IN_MILLIS) return (delta / DAY_IN_MILLIS) + " 天前";
        return formatDate(time);
    }

    public static CharSequence getRelativeTimeSpanString(long time) {
        return getRelativeTimeSpanString(time, System.currentTimeMillis(), MINUTE_IN_MILLIS);
    }

    public static CharSequence getRelativeTimeSpanString(long time, boolean withPreposition) {
        return getRelativeTimeSpanString(time);
    }

    public static CharSequence getRelativeDateTimeString(Context c, long time, long transitionResolution,
            long minResolution, int flags) {
        return getRelativeTimeSpanString(time, System.currentTimeMillis(), minResolution, flags);
    }

    public static boolean isToday(long when) {
        return isTodayBoolean(when);
    }

    private static boolean isTodayBoolean(long when) {
        Calendar a = Calendar.getInstance();
        Calendar b = Calendar.getInstance();
        b.setTimeInMillis(when);
        return a.get(Calendar.YEAR) == b.get(Calendar.YEAR)
                && a.get(Calendar.DAY_OF_YEAR) == b.get(Calendar.DAY_OF_YEAR);
    }

    public static String formatDateTime(Context context, long millis, int flags) {
        if ((flags & FORMAT_SHOW_TIME) != 0) return formatTime(context, millis);
        return formatDate(millis);
    }

    public static String formatTime(Context context, long millis) {
        Calendar c = Calendar.getInstance();
        c.setTimeInMillis(millis);
        int hour = c.get(Calendar.HOUR_OF_DAY);
        int minute = c.get(Calendar.MINUTE);
        return two(hour) + ":" + two(minute);
    }

    public static String formatTime(Context context, Calendar calendar) {
        return formatTime(context, calendar.getTimeInMillis());
    }

    public static String formatDateRange(Context context, long startMillis, long endMillis, int flags) {
        return formatDate(startMillis);
    }

    public static java.util.Formatter formatDateRange(Context context, java.util.Formatter formatter,
            long startMillis, long endMillis, int flags) {
        return formatter == null ? formatter : formatter.format("%s", formatDate(startMillis));
    }

    public static java.util.Formatter formatDateRange(Context context, java.util.Formatter formatter,
            long startMillis, long endMillis, int flags, String timeZone) {
        return formatDateRange(context, formatter, startMillis, endMillis, flags);
    }

    public static String formatElapsedTime(long elapsedSeconds) {
        return formatElapsedTime(null, elapsedSeconds);
    }

    public static String formatElapsedTime(StringBuilder recycle, long elapsedSeconds) {
        long hours = elapsedSeconds / 3600;
        long minutes = (elapsedSeconds % 3600) / 60;
        long seconds = elapsedSeconds % 60;
        StringBuilder sb = recycle != null ? recycle : new StringBuilder();
        sb.setLength(0);
        if (hours > 0) {
            sb.append(hours).append(':').append(two(minutes)).append(':').append(two(seconds));
        } else {
            sb.append(minutes).append(':').append(two(seconds));
        }
        return sb.toString();
    }

    public static CharSequence formatDuration(long millis) {
        long seconds = millis / 1000;
        if (seconds < 60) return seconds + "秒";
        if (seconds < 3600) return (seconds / 60) + "分钟";
        return (seconds / 3600) + "小时";
    }

    public static CharSequence formatDuration(long millis, int abbrev) {
        return formatDuration(millis);
    }

    public static String getDayOfWeekString(int dayOfWeek, int abbrev) {
        String[] names = { "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六" };
        return names[Math.max(0, Math.min(6, dayOfWeek - 1))];
    }

    public static String getAMPMString(int ampm) {
        return ampm == 0 ? "上午" : "下午";
    }

    public static String getMonthDayString(int month, int day) {
        return (month + 1) + "月" + day + "日";
    }

    public static String getMonthString(int month, int abbrev) {
        return (month + 1) + "月";
    }

    private static String formatDate(long millis) {
        Calendar c = Calendar.getInstance();
        c.setTimeInMillis(millis);
        return c.get(Calendar.YEAR) + "-" + two(c.get(Calendar.MONTH) + 1) + "-"
                + two(c.get(Calendar.DAY_OF_MONTH));
    }

    private static String two(long v) { return two((int) v); }

    private static String two(int v) {
        return v < 10 ? "0" + v : String.valueOf(v);
    }
}
