package android.net;

/**
 * Guest 侧 android.net.UrlQuerySanitizer（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class UrlQuerySanitizer {

    public UrlQuerySanitizer() {
    }

    public UrlQuerySanitizer(java.lang.String a0) {
    }

    public android.net.UrlQuerySanitizer.ValueSanitizer getUnregisteredParameterValueSanitizer() {
        return null;
    }

    public void setUnregisteredParameterValueSanitizer(android.net.UrlQuerySanitizer.ValueSanitizer a0) {
    }

    public static android.net.UrlQuerySanitizer.ValueSanitizer getAllIllegal() {
        return null;
    }

    public static android.net.UrlQuerySanitizer.ValueSanitizer getAllButNulLegal() {
        return null;
    }

    public static android.net.UrlQuerySanitizer.ValueSanitizer getAllButWhitespaceLegal() {
        return null;
    }

    public static android.net.UrlQuerySanitizer.ValueSanitizer getUrlLegal() {
        return null;
    }

    public static android.net.UrlQuerySanitizer.ValueSanitizer getUrlAndSpaceLegal() {
        return null;
    }

    public static android.net.UrlQuerySanitizer.ValueSanitizer getAmpLegal() {
        return null;
    }

    public static android.net.UrlQuerySanitizer.ValueSanitizer getAmpAndSpaceLegal() {
        return null;
    }

    public static android.net.UrlQuerySanitizer.ValueSanitizer getSpaceLegal() {
        return null;
    }

    public static android.net.UrlQuerySanitizer.ValueSanitizer getAllButNulAndAngleBracketsLegal() {
        return null;
    }

    public void parseUrl(java.lang.String a0) {
    }

    public void parseQuery(java.lang.String a0) {
    }

    public java.util.Set getParameterSet() {
        return null;
    }

    public java.util.List getParameterList() {
        return null;
    }

    public boolean hasParameter(java.lang.String a0) {
        return false;
    }

    public java.lang.String getValue(java.lang.String a0) {
        return null;
    }

    public void registerParameter(java.lang.String a0, android.net.UrlQuerySanitizer.ValueSanitizer a1) {
    }

    public void registerParameters(java.lang.String[] a0, android.net.UrlQuerySanitizer.ValueSanitizer a1) {
    }

    public void setAllowUnregisteredParamaters(boolean a0) {
    }

    public boolean getAllowUnregisteredParamaters() {
        return false;
    }

    public void setPreferFirstRepeatedParameter(boolean a0) {
    }

    public boolean getPreferFirstRepeatedParameter() {
        return false;
    }

    public void parseEntry(java.lang.String a0, java.lang.String a1) {
    }

    public void addSanitizedEntry(java.lang.String a0, java.lang.String a1) {
    }

    public android.net.UrlQuerySanitizer.ValueSanitizer getValueSanitizer(java.lang.String a0) {
        return null;
    }

    public android.net.UrlQuerySanitizer.ValueSanitizer getEffectiveValueSanitizer(java.lang.String a0) {
        return null;
    }

    public java.lang.String unescape(java.lang.String a0) {
        return null;
    }

    public boolean isHexDigit(char a0) {
        return false;
    }

    public int decodeHexDigit(char a0) {
        return 0;
    }

    public void clear() {
    }

    public class IllegalCharacterValueSanitizer implements android.net.UrlQuerySanitizer.ValueSanitizer {

        public static final int ALL_BUT_NUL_AND_ANGLE_BRACKETS_LEGAL = 1439;
        public static final int ALL_BUT_NUL_LEGAL = 1535;
        public static final int ALL_BUT_WHITESPACE_LEGAL = 1532;
        public static final int ALL_ILLEGAL = 0;
        public static final int ALL_OK = 2047;
        public static final int ALL_WHITESPACE_OK = 3;
        public static final int AMP_AND_SPACE_LEGAL = 129;
        public static final int AMP_LEGAL = 128;
        public static final int AMP_OK = 128;
        public static final int DQUOTE_OK = 8;
        public static final int GT_OK = 64;
        public static final int LT_OK = 32;
        public static final int NON_7_BIT_ASCII_OK = 4;
        public static final int NUL_OK = 512;
        public static final int OTHER_WHITESPACE_OK = 2;
        public static final int PCT_OK = 256;
        public static final int SCRIPT_URL_OK = 1024;
        public static final int SPACE_LEGAL = 1;
        public static final int SPACE_OK = 1;
        public static final int SQUOTE_OK = 16;
        public static final int URL_AND_SPACE_LEGAL = 405;
        public static final int URL_LEGAL = 404;

        public IllegalCharacterValueSanitizer() {
        }

        public IllegalCharacterValueSanitizer(int a0) {
        }

        public java.lang.String sanitize(java.lang.String a0) {
            return null;
        }
    }

    public class ParameterValuePair {

        public java.lang.String mParameter = null;
        public java.lang.String mValue = null;

        public ParameterValuePair() {
        }

        public ParameterValuePair(android.net.UrlQuerySanitizer a0, java.lang.String a1, java.lang.String a2) {
        }
    }

    public interface ValueSanitizer {

        default java.lang.String sanitize(java.lang.String a0) {
            return null;
        }
    }
}
