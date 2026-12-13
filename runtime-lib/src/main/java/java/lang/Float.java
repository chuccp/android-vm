package java.lang;

/**
 * Guest 侧 java.lang.Float（lib owner）。
 *
 * <p>与 Integer 同型：值类型放 lib，实例自持 value 字段，方法由 guest 字节码实现。
 * TypedArray.getInt 等资源面在换算时会用到 Float，缺了会沿类链炸成
 * NoClassDefFoundError。
 */
public final class Float extends Number implements Comparable<Float> {

    private static final long serialVersionUID = -2671257302660747028L;

    public static final float MIN_VALUE = 1.4E-45f;
    public static final float MAX_VALUE = 3.4028235E38f;
    public static final float POSITIVE_INFINITY = 1.0f / 0.0f;
    public static final float NEGATIVE_INFINITY = -1.0f / 0.0f;
    public static final float NaN = 0.0f / 0.0f;
    public static final int SIZE = 32;
    public static final int BYTES = 4;

    public static final Class<Float> TYPE = (Class<Float>) VmPrimitiveTypes.type('F');

    private final float value;

    public Float(float value) {
        this.value = value;
    }

    public Float(double value) {
        this.value = (float) value;
    }

    public Float(String s) {
        this.value = parseFloat(s);
    }

    public static Float valueOf(float f) {
        return new Float(f);
    }

    public static Float valueOf(String s) {
        return new Float(parseFloat(s));
    }

    public static float parseFloat(String s) {
        return (float) Double.parseDouble(s);
    }

    public static boolean isNaN(float v) {
        return v != v;
    }

    public static boolean isInfinite(float v) {
        return v == POSITIVE_INFINITY || v == NEGATIVE_INFINITY;
    }

    public static boolean isFinite(float f) {
        return !isNaN(f) && !isInfinite(f);
    }

    public static int floatToIntBits(float value) {
        if (isNaN(value)) return 0x7fc00000;
        return floatToRawIntBits(value);
    }

    public static native int floatToRawIntBits(float value);

    public static native float intBitsToFloat(int bits);

    public boolean isNaN() {
        return isNaN(value);
    }

    public boolean isInfinite() {
        return isInfinite(value);
    }

    @Override
    public int intValue() {
        return (int) value;
    }

    @Override
    public long longValue() {
        return (long) value;
    }

    @Override
    public float floatValue() {
        return value;
    }

    @Override
    public double doubleValue() {
        return value;
    }

    @Override
    public int compareTo(Float another) {
        return compare(value, another.value);
    }

    public static int compare(float f1, float f2) {
        if (f1 < f2) return -1;
        if (f1 > f2) return 1;
        int thisBits = floatToIntBits(f1);
        int anotherBits = floatToIntBits(f2);
        return thisBits == anotherBits ? 0 : (thisBits < anotherBits ? -1 : 1);
    }

    @Override
    public boolean equals(Object obj) {
        return (obj instanceof Float) && floatToIntBits(((Float) obj).value) == floatToIntBits(value);
    }

    @Override
    public int hashCode() {
        return floatToIntBits(value);
    }

    @Override
    public String toString() {
        return toString(value);
    }

    public static String toString(float f) {
        return Double.toString(f);
    }
}
