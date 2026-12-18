package android.util;

/**
 * Guest 侧 android.util.Half（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class Half extends java.lang.Number implements java.lang.Comparable<Half> {

    public static final short EPSILON = (short) 5120;
    public static final short LOWEST_VALUE = (short) -1025;
    public static final int MAX_EXPONENT = 15;
    public static final short MAX_VALUE = (short) 31743;
    public static final int MIN_EXPONENT = -14;
    public static final short MIN_NORMAL = (short) 1024;
    public static final short MIN_VALUE = (short) 1;
    public static final short NEGATIVE_INFINITY = (short) -1024;
    public static final short NEGATIVE_ZERO = (short) -32768;
    public static final short NaN = (short) 32256;
    public static final short POSITIVE_INFINITY = (short) 31744;
    public static final short POSITIVE_ZERO = (short) 0;
    public static final int SIZE = 16;

    public Half() {
    }

    public Half(short a0) {
    }

    public Half(float a0) {
    }

    public Half(double a0) {
    }

    public Half(java.lang.String a0) {
    }

    public short halfValue() {
        return (short) 0;
    }

    public byte byteValue() {
        return (byte) 0;
    }

    public short shortValue() {
        return (short) 0;
    }

    public int intValue() {
        return 0;
    }

    public long longValue() {
        return 0L;
    }

    public float floatValue() {
        return 0.0f;
    }

    public double doubleValue() {
        return 0.0;
    }

    public boolean isNaN() {
        return false;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }

    public int compareTo(android.util.Half a0) {
        return 0;
    }

    public static int hashCode(short a0) {
        return 0;
    }

    public static int compare(short a0, short a1) {
        return 0;
    }

    public static short halfToShortBits(short a0) {
        return (short) 0;
    }

    public static int halfToIntBits(short a0) {
        return 0;
    }

    public static int halfToRawIntBits(short a0) {
        return 0;
    }

    public static short intBitsToHalf(int a0) {
        return (short) 0;
    }

    public static short copySign(short a0, short a1) {
        return (short) 0;
    }

    public static short abs(short a0) {
        return (short) 0;
    }

    public static short round(short a0) {
        return (short) 0;
    }

    public static short ceil(short a0) {
        return (short) 0;
    }

    public static short floor(short a0) {
        return (short) 0;
    }

    public static short trunc(short a0) {
        return (short) 0;
    }

    public static short min(short a0, short a1) {
        return (short) 0;
    }

    public static short max(short a0, short a1) {
        return (short) 0;
    }

    public static boolean less(short a0, short a1) {
        return false;
    }

    public static boolean lessEquals(short a0, short a1) {
        return false;
    }

    public static boolean greater(short a0, short a1) {
        return false;
    }

    public static boolean greaterEquals(short a0, short a1) {
        return false;
    }

    public static boolean equals(short a0, short a1) {
        return false;
    }

    public static int getSign(short a0) {
        return 0;
    }

    public static int getExponent(short a0) {
        return 0;
    }

    public static int getSignificand(short a0) {
        return 0;
    }

    public static boolean isInfinite(short a0) {
        return false;
    }

    public static boolean isNaN(short a0) {
        return false;
    }

    public static boolean isNormalized(short a0) {
        return false;
    }

    public static float toFloat(short a0) {
        return 0.0f;
    }

    public static short toHalf(float a0) {
        return (short) 0;
    }

    public static android.util.Half valueOf(short a0) {
        return null;
    }

    public static android.util.Half valueOf(float a0) {
        return null;
    }

    public static android.util.Half valueOf(java.lang.String a0) {
        return null;
    }

    public static short parseHalf(java.lang.String a0) {
        return (short) 0;
    }

    public static java.lang.String toString(short a0) {
        return null;
    }

    public static java.lang.String toHexString(short a0) {
        return null;
    }
}
