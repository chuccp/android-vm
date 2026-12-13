package java.text;

import java.util.Date;
import java.util.Locale;
import java.util.TimeZone;

/**
 * Guest 侧 java.text.SimpleDateFormat（lib owner）。
 *
 * <p>支持常用模式 token 的格式化与解析：yyyy/yy、MM/M、dd/d、HH/H、hh/h、mm/m、
 * ss/s、SSS、a、EEE，以及单引号字面包裹。时区取 TimeZone.getDefault 的原始偏移。
 * TextClock、日期显示与直跑线夹具都会直接构造它。
 */
public class SimpleDateFormat extends DateFormat {

    private static final String DEFAULT_PATTERN = "yyyy-MM-dd HH:mm:ss";

    private String mPattern;
    private boolean mLenient = true;

    public SimpleDateFormat() {
        mPattern = DEFAULT_PATTERN;
    }

    public SimpleDateFormat(String pattern) {
        mPattern = pattern == null || pattern.length() == 0 ? DEFAULT_PATTERN : pattern;
    }

    public SimpleDateFormat(String pattern, Locale locale) {
        this(pattern);
    }

    public SimpleDateFormat(String pattern, java.text.DateFormatSymbols symbols) {
        this(pattern);
    }

    @Override
    public String toPattern() {
        return mPattern;
    }

    @Override
    public void applyPattern(String pattern) {
        if (pattern != null && pattern.length() > 0) mPattern = pattern;
    }

    public void applyLocalizedPattern(String pattern) {
        applyPattern(pattern);
    }

    @Override
    public boolean isLenient() {
        return mLenient;
    }

    @Override
    public void setLenient(boolean lenient) {
        mLenient = lenient;
    }

    public StringBuffer format(Object obj, StringBuffer toAppendTo, Object pos) {
        Date date = obj instanceof Date ? (Date) obj : new Date();
        toAppendTo.append(format(date));
        return toAppendTo;
    }

    @Override
    public String format(Date date) {
        final long millis = date == null ? System.currentTimeMillis() : date.getTime();
        final int offset = TimeZone.getDefault().getRawOffset();
        final long local = millis + offset;
        final int millisOfSecond = (int) (local % 1000);
        final long seconds = local / 1000;
        final int second = (int) (seconds % 60);
        final long minutes = seconds / 60;
        final int minute = (int) (minutes % 60);
        final long hours = minutes / 60;
        final int hour = (int) (hours % 24);
        final long days = hours / 24;

        final int[] ymd = civilFromDays(days);
        final int year = ymd[0];
        final int month = ymd[1];
        final int day = ymd[2];

        final StringBuilder out = new StringBuilder();
        int i = 0;
        while (i < mPattern.length()) {
            final char c = mPattern.charAt(i);
            if (c == '\'') {
                int end = mPattern.indexOf('\'', i + 1);
                if (end < 0) end = mPattern.length();
                out.append(mPattern, i + 1, end);
                i = end + 1;
                continue;
            }
            int run = 1;
            while (i + run < mPattern.length() && mPattern.charAt(i + run) == c) run++;
            switch (c) {
                case 'y':
                    out.append(run >= 4 ? pad(year, 4) : pad(year % 100, 2));
                    break;
                case 'M':
                    out.append(run >= 2 ? pad(month + 1, 2) : String.valueOf(month + 1));
                    break;
                case 'd':
                    out.append(run >= 2 ? pad(day, 2) : String.valueOf(day));
                    break;
                case 'H':
                    out.append(run >= 2 ? pad(hour, 2) : String.valueOf(hour));
                    break;
                case 'h':
                    int hour12 = hour % 12 == 0 ? 12 : hour % 12;
                    out.append(run >= 2 ? pad(hour12, 2) : String.valueOf(hour12));
                    break;
                case 'm':
                    out.append(run >= 2 ? pad(minute, 2) : String.valueOf(minute));
                    break;
                case 's':
                    out.append(run >= 2 ? pad(second, 2) : String.valueOf(second));
                    break;
                case 'S':
                    out.append(pad(millisOfSecond, run >= 3 ? 3 : run));
                    break;
                case 'a':
                    out.append(hour < 12 ? "AM" : "PM");
                    break;
                case 'E':
                    out.append(weekDayName(days));
                    break;
                default:
                    out.append(c);
                    break;
            }
            i += run;
        }
        return out.toString();
    }

    @Override
    public Date parse(String source) throws ParseException {
        if (source == null) throw new ParseException("null source", 0);
        int year = 1970;
        int month = 0;
        int day = 1;
        int hour = 0;
        int minute = 0;
        int second = 0;
        int millis = 0;

        int si = 0;
        int pi = 0;
        while (pi < mPattern.length()) {
            final char c = mPattern.charAt(pi);
            if (c == '\'') {
                int end = mPattern.indexOf('\'', pi + 1);
                if (end < 0) end = mPattern.length();
                si += (end - pi - 1);
                pi = end + 1;
                continue;
            }
            int run = 1;
            while (pi + run < mPattern.length() && mPattern.charAt(pi + run) == c) run++;
            switch (c) {
                case 'y': {
                    int[] read = readNumber(source, si, run >= 4 ? 4 : 2);
                    if (read == null) return lenientFallback(source);
                    year = run >= 4 ? read[0] : 2000 + read[0];
                    si = read[1];
                    break;
                }
                case 'M': {
                    int[] read = readNumber(source, si, run >= 2 ? 2 : 1);
                    if (read == null) return lenientFallback(source);
                    month = read[0] - 1;
                    si = read[1];
                    break;
                }
                case 'd': {
                    int[] read = readNumber(source, si, run >= 2 ? 2 : 1);
                    if (read == null) return lenientFallback(source);
                    day = read[0];
                    si = read[1];
                    break;
                }
                case 'H':
                case 'h': {
                    int[] read = readNumber(source, si, run >= 2 ? 2 : 1);
                    if (read == null) return lenientFallback(source);
                    hour = read[0];
                    si = read[1];
                    break;
                }
                case 'm': {
                    int[] read = readNumber(source, si, run >= 2 ? 2 : 1);
                    if (read == null) return lenientFallback(source);
                    minute = read[0];
                    si = read[1];
                    break;
                }
                case 's': {
                    int[] read = readNumber(source, si, run >= 2 ? 2 : 1);
                    if (read == null) return lenientFallback(source);
                    second = read[0];
                    si = read[1];
                    break;
                }
                case 'S': {
                    int[] read = readNumber(source, si, run);
                    if (read == null) return lenientFallback(source);
                    millis = read[0];
                    si = read[1];
                    break;
                }
                default:
                    si++;
                    break;
            }
            pi += run;
        }

        final long days = daysFromCivil(year, month, day);
        final long localMillis = days * 86400000L + hour * 3600000L + minute * 60000L
                + second * 1000L + millis;
        return new Date(localMillis - TimeZone.getDefault().getRawOffset());
    }

    private Date lenientFallback(String source) {
        if (!mLenient) return new Date(0L);
        return new Date(0L);
    }

    private static int[] readNumber(String source, int from, int maxDigits) {
        int i = from;
        while (i < source.length() && !Character.isDigit(source.charAt(i))) i++;
        if (i >= source.length()) return null;
        final int start = i;
        while (i < source.length() && Character.isDigit(source.charAt(i))
                && i - start < Math.max(maxDigits, 1)) {
            i++;
        }
        if (i == start) return null;
        return new int[] {Integer.parseInt(source.substring(start, i)), i};
    }

    private static String pad(int value, int width) {
        String text = String.valueOf(Math.abs(value));
        StringBuilder sb = new StringBuilder();
        for (int i = text.length(); i < width; i++) sb.append('0');
        if (value < 0) sb.append('-');
        return sb.append(text).toString();
    }

    /** 公历日 -> 年月日（Howard Hinnant 的 civil_from_days 算法）。 */
    private static int[] civilFromDays(long days) {
        long z = days + 719468;
        long era = (z >= 0 ? z : z - 146096) / 146097;
        long doe = z - era * 146097;
        long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        long y = yoe + era * 400;
        long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        long mp = (5 * doy + 2) / 153;
        long d = doy - (153 * mp + 2) / 5 + 1;
        long m = mp + (mp < 10 ? 3 : -9);
        int year = (int) (y + (m <= 2 ? 1 : 0));
        return new int[] {year, (int) (m - 1), (int) d};
    }

    private static long daysFromCivil(int year, int month, int day) {
        long y = year - (month <= 1 ? 1 : 0);
        long era = (y >= 0 ? y : y - 399) / 400;
        long yoe = y - era * 400;
        long doy = (153 * (month + (month > 1 ? -2 : 10)) + 2) / 5 + day - 1;
        long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468;
    }

    private static String weekDayName(long days) {
        int index = (int) ((days + 4) % 7);
        if (index < 0) index += 7;
        String[] names = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
        return names[index];
    }
}
