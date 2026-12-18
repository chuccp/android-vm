package android.util;

/**
 * Guest 侧 android.util.Rational（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class Rational extends java.lang.Number implements java.lang.Comparable<Rational> {

    public static final android.util.Rational NEGATIVE_INFINITY = null;
    public static final android.util.Rational NaN = null;
    public static final android.util.Rational POSITIVE_INFINITY = null;
    public static final android.util.Rational ZERO = null;

    public Rational() {
    }

    public Rational(int a0, int a1) {
    }

    public int getNumerator() {
        return 0;
    }

    public int getDenominator() {
        return 0;
    }

    public boolean isNaN() {
        return false;
    }

    public boolean isInfinite() {
        return false;
    }

    public boolean isFinite() {
        return false;
    }

    public boolean isZero() {
        return false;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }

    public int hashCode() {
        return 0;
    }

    public double doubleValue() {
        return 0.0;
    }

    public float floatValue() {
        return 0.0f;
    }

    public int intValue() {
        return 0;
    }

    public long longValue() {
        return 0L;
    }

    public short shortValue() {
        return (short) 0;
    }

    public int compareTo(android.util.Rational a0) {
        return 0;
    }

    public static android.util.Rational parseRational(java.lang.String a0) {
        return null;
    }
}
