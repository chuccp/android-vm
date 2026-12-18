package android.text.util;

/**
 * Guest 侧 android.text.util.Linkify（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Linkify {

    public static final int ALL = 15;
    public static final int EMAIL_ADDRESSES = 2;
    public static final int MAP_ADDRESSES = 8;
    public static final int PHONE_NUMBERS = 4;
    public static final int WEB_URLS = 1;
    public static final android.text.util.Linkify.MatchFilter sPhoneNumberMatchFilter = null;
    public static final android.text.util.Linkify.TransformFilter sPhoneNumberTransformFilter = null;
    public static final android.text.util.Linkify.MatchFilter sUrlMatchFilter = null;

    public Linkify() {
    }

    public static boolean addLinks(android.text.Spannable a0, int a1) {
        return false;
    }

    public static boolean addLinks(android.text.Spannable a0, int a1, java.util.function.Function a2) {
        return false;
    }

    public static boolean addLinks(android.widget.TextView a0, int a1) {
        return false;
    }

    public static void addLinks(android.widget.TextView a0, java.util.regex.Pattern a1, java.lang.String a2) {
    }

    public static void addLinks(android.widget.TextView a0, java.util.regex.Pattern a1, java.lang.String a2, android.text.util.Linkify.MatchFilter a3, android.text.util.Linkify.TransformFilter a4) {
    }

    public static void addLinks(android.widget.TextView a0, java.util.regex.Pattern a1, java.lang.String a2, java.lang.String[] a3, android.text.util.Linkify.MatchFilter a4, android.text.util.Linkify.TransformFilter a5) {
    }

    public static boolean addLinks(android.text.Spannable a0, java.util.regex.Pattern a1, java.lang.String a2) {
        return false;
    }

    public static boolean addLinks(android.text.Spannable a0, java.util.regex.Pattern a1, java.lang.String a2, android.text.util.Linkify.MatchFilter a3, android.text.util.Linkify.TransformFilter a4) {
        return false;
    }

    public static boolean addLinks(android.text.Spannable a0, java.util.regex.Pattern a1, java.lang.String a2, java.lang.String[] a3, android.text.util.Linkify.MatchFilter a4, android.text.util.Linkify.TransformFilter a5) {
        return false;
    }

    public static boolean addLinks(android.text.Spannable a0, java.util.regex.Pattern a1, java.lang.String a2, java.lang.String[] a3, android.text.util.Linkify.MatchFilter a4, android.text.util.Linkify.TransformFilter a5, java.util.function.Function a6) {
        return false;
    }

    public interface MatchFilter {

        default boolean acceptMatch(java.lang.CharSequence a0, int a1, int a2) {
            return false;
        }
    }

    public interface TransformFilter {

        default java.lang.String transformUrl(java.util.regex.Matcher a0, java.lang.String a1) {
            return null;
        }
    }
}
