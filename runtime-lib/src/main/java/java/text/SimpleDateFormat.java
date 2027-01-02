package java.text;

import java.util.Date;
import java.util.Locale;
import java.util.TimeZone;

public class SimpleDateFormat extends DateFormat {
    private String pattern;
    private boolean lenient = true;

    public SimpleDateFormat() {
        this("M/d/yy, h:mm a", Locale.getDefault());
    }

    public SimpleDateFormat(String pattern) {
        this(pattern, Locale.getDefault());
    }

    public SimpleDateFormat(String pattern, Locale locale) {
        if (pattern == null) throw new NullPointerException("pattern");
        this.pattern = pattern;
        this.locale = locale == null ? Locale.getDefault() : locale;
    }

    // Java 从 DateFormat 继承的静态工厂；部分调用点以 SimpleDateFormat 为
    // 方法解析起始类，补齐同签名的静态转发保持与 AOSP 行为一致。
    public static DateFormat getDateInstance() {
        return DateFormat.getDateInstance(DateFormat.DEFAULT);
    }

    public static DateFormat getDateInstance(int style) {
        return DateFormat.getDateInstance(style);
    }

    public static DateFormat getDateInstance(int style, Locale locale) {
        return DateFormat.getDateInstance(style, locale);
    }

    public static DateFormat getTimeInstance() {
        return DateFormat.getTimeInstance(DateFormat.DEFAULT);
    }

    public static DateFormat getTimeInstance(int style) {
        return DateFormat.getTimeInstance(style);
    }

    public static DateFormat getTimeInstance(int style, Locale locale) {
        return DateFormat.getTimeInstance(style, locale);
    }

    public static DateFormat getDateTimeInstance() {
        return DateFormat.getDateTimeInstance();
    }

    public static DateFormat getDateTimeInstance(int dateStyle, int timeStyle) {
        return DateFormat.getDateTimeInstance(dateStyle, timeStyle);
    }

    public static DateFormat getDateTimeInstance(int dateStyle, int timeStyle,
            Locale locale) {
        return DateFormat.getDateTimeInstance(dateStyle, timeStyle, locale);
    }

    public void applyPattern(String pattern) {
        if (pattern == null) throw new NullPointerException("pattern");
        this.pattern = pattern;
    }

    public String toPattern() {
        return pattern;
    }

    public String toLocalizedPattern() {
        return pattern;
    }

    public void setLenient(boolean lenient) {
        this.lenient = lenient;
    }

    public boolean isLenient() {
        return lenient;
    }

    public void setTimeZone(TimeZone timeZone) {
        this.timeZone = timeZone;
    }

    public TimeZone getTimeZone() {
        return timeZone;
    }

    public final String format(Date date) {
        return format(date, new StringBuffer(), new FieldPosition(0)).toString();
    }

    public StringBuffer format(Object value, StringBuffer target,
            FieldPosition position) {
        if (value instanceof Date) {
            return format((Date) value, target, position);
        }
        if (value instanceof Number) {
            return format(
                    new Date(((Number) value).longValue()),
                    target,
                    position);
        }
        throw new IllegalArgumentException("Cannot format given Object");
    }

    @Override
    public StringBuffer format(Date date, StringBuffer target,
            FieldPosition position) {
        target.append(formatPattern(date.getTime()));
        return target;
    }

    @Override
    public Date parse(String source) throws ParseException {
        return new Date(parsePattern(source));
    }

    @Override
    public Object clone() {
        SimpleDateFormat copy = new SimpleDateFormat(pattern, locale);
        copy.timeZone = timeZone;
        copy.lenient = lenient;
        return copy;
    }

    private String formatPattern(long millis) {
        long localMillis = millis + timeZone.getOffset(millis);
        long epochDay = floorDiv(localMillis, 86_400_000L);
        int[] date = dateFromEpochDay(epochDay);
        int millisOfDay = (int) floorMod(localMillis, 86_400_000L);
        int hour = millisOfDay / 3_600_000;
        int minute = millisOfDay / 60_000 % 60;
        int second = millisOfDay / 1000 % 60;
        int millisecond = millisOfDay % 1000;
        int weekday = (int) floorMod(epochDay + 4, 7);

        StringBuilder output = new StringBuilder(pattern.length() + 16);
        for (int index = 0; index < pattern.length();) {
            char token = pattern.charAt(index);
            if (token == '\'') {
                index++;
                while (index < pattern.length() &&
                        pattern.charAt(index) != '\'') {
                    output.append(pattern.charAt(index++));
                }
                if (index < pattern.length()) index++;
                continue;
            }
            if (!isPatternLetter(token)) {
                output.append(token);
                index++;
                continue;
            }
            int end = index + 1;
            while (end < pattern.length() &&
                    pattern.charAt(end) == token) {
                end++;
            }
            int count = end - index;
            switch (token) {
                case 'y':
                    int year = count == 2 ? date[0] % 100 : date[0];
                    appendNumber(output, year, count == 1 ? 1 : count);
                    break;
                case 'M':
                    if (count >= 4) {
                        output.append(LONG_MONTHS[date[1] - 1]);
                    } else if (count == 3) {
                        output.append(MONTHS[date[1] - 1]);
                    } else {
                        appendNumber(output, date[1], count);
                    }
                    break;
                case 'd':
                    appendNumber(output, date[2], count);
                    break;
                case 'H':
                    appendNumber(output, hour, count);
                    break;
                case 'h':
                    appendNumber(output, hour % 12 == 0 ? 12 : hour % 12, count);
                    break;
                case 'm':
                    appendNumber(output, minute, count);
                    break;
                case 's':
                    appendNumber(output, second, count);
                    break;
                case 'S':
                    appendNumber(output, millisecond, Math.max(3, count));
                    break;
                case 'a':
                    output.append(hour < 12 ? "AM" : "PM");
                    break;
                case 'E':
                    output.append(WEEKDAYS[weekday]);
                    break;
                case 'z':
                    output.append(timeZone.getID());
                    break;
                case 'Z':
                    appendZone(output, timeZone.getRawOffset());
                    break;
                default:
                    for (int repeat = 0; repeat < count; repeat++) {
                        output.append(token);
                    }
                    break;
            }
            index = end;
        }
        return output.toString();
    }

    private long parsePattern(String source) throws ParseException {
        int year = 1970;
        int month = 1;
        int day = 1;
        int hour = 0;
        int minute = 0;
        int second = 0;
        int millisecond = 0;
        boolean twelveHour = false;
        boolean afternoon = false;
        int tzOffsetMinutes = Integer.MIN_VALUE;
        int cursor = 0;
        final int length = source.length();

        for (int index = 0; index < pattern.length();) {
            char token = pattern.charAt(index);
            if (token == '\'') {
                index++;
                while (index < pattern.length() &&
                        pattern.charAt(index) != '\'') {
                    if (cursor >= length ||
                            source.charAt(cursor) != pattern.charAt(index)) {
                        throw new ParseException("Unparseable date", cursor);
                    }
                    cursor++;
                    index++;
                }
                if (index < pattern.length()) index++;
                continue;
            }
            if (!isPatternLetter(token)) {
                if (token == ' ' || token == '\t') {
                    // SimpleDateFormat 把未加引号的空白当作可匹配任意空白段。
                    if (cursor >= length || !isSpace(source.charAt(cursor))) {
                        throw new ParseException("Unparseable date", cursor);
                    }
                    while (cursor < length && isSpace(source.charAt(cursor))) cursor++;
                    index++;
                    continue;
                }
                if (cursor >= length || source.charAt(cursor++) != token) {
                    throw new ParseException("Unparseable date", cursor);
                }
                index++;
                continue;
            }
            int end = index + 1;
            while (end < pattern.length() && pattern.charAt(end) == token) {
                end++;
            }
            int count = end - index;
            int value = 0;
            int digitsRead = 0;
            if (isDigitToken(token)) {
                if (count == 1) {
                    // AOSP/Java：单个数值模式字母是可变位宽数字（如 M 可解析 12）。
                    int startCursor = cursor;
                    while (cursor < length) {
                        char c = source.charAt(cursor);
                        if (c < '0' || c > '9') break;
                        value = value * 10 + (c - '0');
                        cursor++;
                        digitsRead++;
                    }
                    if (cursor == startCursor) {
                        throw new ParseException("Unparseable date", cursor);
                    }
                } else {
                    if (cursor + count > length) {
                        throw new ParseException("Unparseable date", cursor);
                    }
                    for (int digit = 0; digit < count; digit++) {
                        char c = source.charAt(cursor++);
                        if (c < '0' || c > '9') {
                            throw new ParseException("Unparseable date", cursor);
                        }
                        value = value * 10 + (c - '0');
                        digitsRead++;
                    }
                }
            }
            switch (token) {
                case 'y': year = value < 100 ? 2000 + value : value; break;
                case 'M':
                    if (count >= 3) {
                        month = parseMonthName(source, cursor, count >= 4);
                        // 不改变 cursor：由下面统一消费英文月份名。
                        int wordStart = cursor;
                        while (cursor < length && isAsciiLetter(source.charAt(cursor))) cursor++;
                        if (cursor == wordStart) {
                            throw new ParseException("Unparseable date", cursor);
                        }
                    } else {
                        month = value;
                    }
                    break;
                case 'd': day = value; break;
                case 'H': hour = value; break;
                case 'k': hour = value == 24 ? 0 : value; break;
                case 'h': hour = value; twelveHour = true; break;
                case 'K': hour = value; twelveHour = true; break;
                case 'm': minute = value; break;
                case 's': second = value; break;
                case 'S':
                    if (digitsRead >= 3) {
                        for (int d = 3; d < digitsRead; d++) value /= 10;
                        millisecond = value;
                    } else {
                        millisecond = value;
                        for (int d = digitsRead; d < 3; d++) millisecond *= 10;
                    }
                    break;
                case 'a': {
                    if (cursor + 2 <= length) {
                        String marker = source.substring(cursor, cursor + 2);
                        if ("PM".equalsIgnoreCase(marker)) afternoon = true;
                        else if ("AM".equalsIgnoreCase(marker)) afternoon = false;
                        else if ("\u4e0b\u5348".equals(marker)) afternoon = true;
                        else if ("\u4e0a\u5348".equals(marker)) afternoon = false;
                        else throw new ParseException("Unparseable date", cursor);
                        cursor += 2;
                    } else {
                        throw new ParseException("Unparseable date", cursor);
                    }
                    break;
                }
                case 'E': {
                    int wordStart = cursor;
                    while (cursor < length && isAsciiLetter(source.charAt(cursor))) cursor++;
                    if (cursor == wordStart) {
                        // 中文 Locale：星期X 三个字符（含中文）。
                        while (cursor < length && !isSpace(source.charAt(cursor)) &&
                                source.charAt(cursor) != ',' &&
                                !isAsciiDigit(source.charAt(cursor))) {
                            cursor++;
                        }
                    }
                    if (cursor == wordStart) {
                        throw new ParseException("Unparseable date", cursor);
                    }
                    break;
                }
                case 'Z':
                case 'X':
                case 'x': {
                    if (cursor >= length) {
                        throw new ParseException("Unparseable date", cursor);
                    }
                    char zone = source.charAt(cursor);
                    if (zone == 'Z' || zone == 'z') {
                        tzOffsetMinutes = 0;
                        cursor++;
                    } else if (zone == '+' || zone == '-') {
                        int sign = zone == '-' ? -1 : 1;
                        cursor++;
                        int zoneStart = cursor;
                        while (cursor < length && isAsciiDigit(source.charAt(cursor))) cursor++;
                        int zoneDigits = cursor - zoneStart;
                        String zoneText = source.substring(zoneStart, cursor);
                        if (cursor < length && source.charAt(cursor) == ':') {
                            cursor++;
                            int minuteStart = cursor;
                            while (cursor < length && isAsciiDigit(source.charAt(cursor))) cursor++;
                            if (cursor - minuteStart == 2 && zoneDigits == 2) {
                                zoneText = zoneText + source.substring(minuteStart, cursor);
                            } else {
                                throw new ParseException("Unparseable date", cursor);
                            }
                        }
                        if (zoneText.length() == 2) {
                            tzOffsetMinutes = sign * Integer.parseInt(zoneText) * 60;
                        } else if (zoneText.length() == 4) {
                            int h = Integer.parseInt(zoneText.substring(0, 2));
                            int m = Integer.parseInt(zoneText.substring(2, 4));
                            tzOffsetMinutes = sign * (h * 60 + m);
                        } else {
                            throw new ParseException("Unparseable date", cursor);
                        }
                    } else {
                        throw new ParseException("Unparseable date", cursor);
                    }
                    break;
                }
                case 'z': {
                    int startZone = cursor;
                    if (source.regionMatches(true, cursor, "GMT", 0, 3) ||
                            source.regionMatches(true, cursor, "UTC", 0, 3)) {
                        cursor += 3;
                    }
                    if (cursor < length && (source.charAt(cursor) == '+' ||
                            source.charAt(cursor) == '-')) {
                        int sign = source.charAt(cursor) == '-' ? -1 : 1;
                        cursor++;
                        int zoneStart = cursor;
                        while (cursor < length && isAsciiDigit(source.charAt(cursor))) cursor++;
                        int zoneDigits = cursor - zoneStart;
                        if (cursor < length && source.charAt(cursor) == ':') cursor++;
                        while (cursor < length && isAsciiDigit(source.charAt(cursor))) cursor++;
                        String zoneText = source.substring(zoneStart, cursor).replace(":", "");
                        if (zoneDigits == 2) {
                            int h = Integer.parseInt(zoneText.substring(0, 2));
                            int m = zoneText.length() >= 4
                                    ? Integer.parseInt(zoneText.substring(2, 4)) : 0;
                            tzOffsetMinutes = sign * (h * 60 + m);
                        } else if (zoneDigits == 4) {
                            int h = Integer.parseInt(zoneText.substring(0, 2));
                            int m = Integer.parseInt(zoneText.substring(2, 4));
                            tzOffsetMinutes = sign * (h * 60 + m);
                        }
                    } else {
                        while (cursor < length && !isSpace(source.charAt(cursor)) &&
                                source.charAt(cursor) != ',' &&
                                !isAsciiDigit(source.charAt(cursor))) {
                            cursor++;
                        }
                        if (source.regionMatches(true, startZone, "GMT", 0, 3) ||
                                source.regionMatches(true, startZone, "UTC", 0, 3)) {
                            tzOffsetMinutes = 0;
                        }
                    }
                    if (cursor == startZone) {
                        throw new ParseException("Unparseable date", cursor);
                    }
                    break;
                }
                case 'D': {
                    // day of year：按 1 月 1 日起算
                    if (value >= 1) {
                        month = 1;
                        day = 1;
                        long epoch = toEpochDay(year, 1, 1) + value - 1;
                        int[] md = dateFromEpochDay(epoch);
                        year = md[0];
                        month = md[1];
                        day = md[2];
                    }
                    break;
                }
                default:
                    // 其他 alphabetic token（u 等）：消费数字或字母，避免 cursor 与源串脱节。
                    if (isDigitToken(token)) {
                        // 已在上面解析 value
                    } else {
                        int wordStart = cursor;
                        while (cursor < length && (isAsciiLetter(source.charAt(cursor)) ||
                                source.charAt(cursor) == '.')) cursor++;
                        if (cursor == wordStart) {
                            cursor = Math.min(length, cursor + count);
                        }
                    }
                    break;
            }
            index = end;
        }
        // SimpleDateFormat.parse(String) 仅要求前缀匹配，允许尾部有多余字符。
        if (twelveHour) {
            hour %= 12;
            if (afternoon) hour += 12;
        }
        if (!lenient) {
            if (month < 1 || month > 12 || day < 1 ||
                    day > lengthOfMonth(year, month) ||
                    hour > 23 || minute > 59 || second > 59) {
                throw new ParseException("Unparseable date", 0);
            }
        }
        long totalMonths = (long) year * 12L + (month - 1);
        long normalizedYear = floorDiv(totalMonths, 12L);
        int normalizedMonth = (int) floorMod(totalMonths, 12L) + 1;
        long epochDay = toEpochDay((int) normalizedYear, normalizedMonth, 1)
                + (day - 1);
        long localMillis = epochDay * 86_400_000L +
            hour * 3_600_000L + minute * 60_000L +
            second * 1000L + millisecond;
        int offset = tzOffsetMinutes != Integer.MIN_VALUE
                ? tzOffsetMinutes * 60_000
                : timeZone.getOffset(localMillis - timeZone.getRawOffset());
        return localMillis - offset;
    }

    private static boolean isSpace(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    }

    private static boolean isAsciiDigit(char c) {
        return c >= '0' && c <= '9';
    }

    private static boolean isAsciiLetter(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    private static int parseMonthName(String source, int cursor, boolean full) {
        for (int m = 0; m < LONG_MONTHS.length; m++) {
            String name = full ? LONG_MONTHS[m] : MONTHS[m];
            if (source.regionMatches(true, cursor, name, 0, name.length())) return m + 1;
        }
        // 宽松：短名匹配长名前缀
        for (int m = 0; m < LONG_MONTHS.length; m++) {
            if (source.regionMatches(true, cursor, MONTHS[m], 0, 3)) return m + 1;
        }
        return 1;
    }

    private static boolean isPatternLetter(char value) {
        return value >= 'a' && value <= 'z' ||
            value >= 'A' && value <= 'Z';
    }

    private static boolean isDigitToken(char value) {
        return value == 'y' || value == 'M' || value == 'd' ||
            value == 'H' || value == 'h' || value == 'm' ||
            value == 's' || value == 'S' || value == 'k' ||
            value == 'K' || value == 'D';
    }

    private static void appendNumber(StringBuilder output, int value, int width) {
        String text = Integer.toString(value);
        for (int index = text.length(); index < width; index++) {
            output.append('0');
        }
        output.append(text);
    }

    private static void appendZone(StringBuilder output, int offset) {
        int minutes = offset / 60_000;
        output.append(minutes < 0 ? '-' : '+');
        minutes = minutes < 0 ? -minutes : minutes;
        appendNumber(output, minutes / 60, 2);
        appendNumber(output, minutes % 60, 2);
    }

    private static int[] dateFromEpochDay(long epochDay) {
        int low = -999_999_999;
        int high = 999_999_999;
        while (low < high) {
            int middle = low + (high - low + 1) / 2;
            if (toEpochDay(middle, 1, 1) <= epochDay) {
                low = middle;
            } else {
                high = middle - 1;
            }
        }
        int dayOfYear = (int) (epochDay - toEpochDay(low, 1, 1)) + 1;
        int month = 1;
        while (dayOfYear > lengthOfMonth(low, month)) {
            dayOfYear -= lengthOfMonth(low, month++);
        }
        return new int[] {low, month, dayOfYear};
    }

    private static int lengthOfMonth(int year, int month) {
        if (month == 2) return isLeapYear(year) ? 29 : 28;
        return DAYS_PER_MONTH[month - 1];
    }

    private static boolean isLeapYear(int year) {
        return (year & 3) == 0 &&
            (year % 100 != 0 || year % 400 == 0);
    }

    private static long toEpochDay(int year, int month, int day) {
        long y = year;
        long m = month;
        long total = 365L * y;
        if (y >= 0) {
            total += (y + 3) / 4 - (y + 99) / 100 + (y + 399) / 400;
        } else {
            total -= y / -4 - y / -100 + y / -400;
        }
        total += (367L * m - 362L) / 12L + day - 1;
        if (m > 2) total -= isLeapYear(year) ? 1 : 2;
        return total - 719_528L;
    }

    private static long floorDiv(long value, long divisor) {
        long result = value / divisor;
        if ((value ^ divisor) < 0 && result * divisor != value) result--;
        return result;
    }

    private static long floorMod(long value, long divisor) {
        return value - floorDiv(value, divisor) * divisor;
    }

    private static final int[] DAYS_PER_MONTH =
        {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    private static final String[] MONTHS =
        {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    private static final String[] LONG_MONTHS =
        {"January", "February", "March", "April", "May", "June",
         "July", "August", "September", "October", "November", "December"};
    private static final String[] WEEKDAYS =
        {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

    // ---- overlay：Format 面 API 补全 ----
    @Override
    public Object parseObject(String source, java.text.ParsePosition pos) {
        try {
            return parse(source);
        } catch (java.text.ParseException e) {
            return null;
        }
    }

    public void set2DigitYearStart(Date startDate) {
    }

}
