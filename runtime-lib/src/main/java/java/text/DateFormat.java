package java.text;

import java.util.Date;
import java.util.TimeZone;

/**
 * Guest 侧 java.text.DateFormat（lib owner，最小面）。
 *
 * <p>实例工厂返回 SimpleDateFormat；格式化/解析语义都由它实现。
 */
public abstract class DateFormat {

    public static final int SHORT = 3;
    public static final int MEDIUM = 2;
    public static final int LONG = 1;
    public static final int FULL = 0;

    public static final int YEAR_FIELD = 1;
    public static final int MONTH_FIELD = 2;
    public static final int DATE_FIELD = 5;
    public static final int HOUR_OF_DAY_FIELD = 11;
    public static final int MINUTE_FIELD = 12;
    public static final int SECOND_FIELD = 13;

    public abstract String format(Date date);

    public abstract Date parse(String source) throws ParseException;

    public abstract String toPattern();

    public abstract void applyPattern(String pattern);

    /** 显式设置的时区；未设置时回落 TimeZone.getDefault()。 */
    private TimeZone mTimeZone;

    public TimeZone getTimeZone() {
        return mTimeZone != null ? mTimeZone : TimeZone.getDefault();
    }

    /**
     * AOSP 同形：绑定格式化用的时区。
     *
     * <p>此前是空实现，SimpleDateFormat 永远按 TimeZone.getDefault()（guest 侧
     * 恒为 GMT）换算：TextClock 显式 setTimeZone("Asia/Shanghai") 也按 GMT 出
     * 文本，与直装差 8 小时。
     */
    public void setTimeZone(TimeZone zone) {
        mTimeZone = zone;
    }

    public boolean isLenient() {
        return true;
    }

    public void setLenient(boolean lenient) {
    }

    public static DateFormat getDateInstance() {
        return new SimpleDateFormat("yyyy-MM-dd");
    }

    public static DateFormat getDateInstance(int style) {
        return getDateInstance();
    }

    public static DateFormat getTimeInstance() {
        return new SimpleDateFormat("HH:mm:ss");
    }

    public static DateFormat getTimeInstance(int style) {
        return getTimeInstance();
    }

    public static DateFormat getDateTimeInstance() {
        return new SimpleDateFormat("yyyy-MM-dd HH:mm:ss");
    }

    public static DateFormat getDateTimeInstance(int dateStyle, int timeStyle) {
        return getDateTimeInstance();
    }
}
