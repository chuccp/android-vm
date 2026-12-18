package android.text.format;

/**
 * Guest 侧 android.text.format.DateFormat（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DateFormat {

    public DateFormat() {
    }

    public static boolean is24HourFormat(android.content.Context a0) {
        return false;
    }

    public static java.lang.String getBestDateTimePattern(java.util.Locale a0, java.lang.String a1) {
        return null;
    }

    public static java.text.DateFormat getTimeFormat(android.content.Context a0) {
        return null;
    }

    public static java.text.DateFormat getDateFormat(android.content.Context a0) {
        return null;
    }

    public static java.text.DateFormat getLongDateFormat(android.content.Context a0) {
        return null;
    }

    public static java.text.DateFormat getMediumDateFormat(android.content.Context a0) {
        return null;
    }

    public static char[] getDateFormatOrder(android.content.Context a0) {
        return null;
    }

    public static java.lang.CharSequence format(java.lang.CharSequence a0, long a1) {
        return null;
    }

    public static java.lang.CharSequence format(java.lang.CharSequence a0, java.util.Date a1) {
        return null;
    }

    public static java.lang.CharSequence format(java.lang.CharSequence a0, java.util.Calendar a1) {
        return null;
    }
}
