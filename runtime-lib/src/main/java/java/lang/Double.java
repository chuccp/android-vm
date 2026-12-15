package java.lang;

/**
 * Guest java.lang.Double. Float.parseFloat and reflection-based numeric XML
 * parsing depend on Double.parseDouble; the VM ships no built-in Double.
 */
public final class Double extends Number implements Comparable<Double> {
    private static final long serialVersionUID = -9172774392245257468L;

    public static final double POSITIVE_INFINITY = 1.0d / 0.0d;
    public static final double NEGATIVE_INFINITY = -1.0d / 0.0d;
    public static final double NaN = 0.0d / 0.0d;
    public static final double MAX_VALUE = 1.7976931348623157E308d;
    public static final double MIN_VALUE = 4.9E-324d;
    public static final int SIZE = 64;
    public static final int BYTES = 8;

    @SuppressWarnings("unchecked")
    public static final Class<Double> TYPE =
            (Class<Double>) VmPrimitiveTypes.type('D');

    private final double value;

    public Double(double value) {
        this.value = value;
    }

    public Double(String s) {
        this.value = parseDouble(s);
    }

    public static Double valueOf(double d) {
        return new Double(d);
    }

    public static Double valueOf(String s) {
        return new Double(parseDouble(s));
    }

    private static boolean isSpace(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
    }

    private static boolean startsWithAt(String s, int offset, String token) {
        if (s.length() - offset < token.length()) return false;
        for (int i = 0; i < token.length(); i++) {
            if (s.charAt(offset + i) != token.charAt(i)) return false;
        }
        return true;
    }

    public static double parseDouble(String s) {
        if (s == null) throw new NumberFormatException("null");
        int length = s.length();
        int start = 0;
        int end = length;
        while (start < end && isSpace(s.charAt(start))) start++;
        while (end > start && isSpace(s.charAt(end - 1))) end--;
        if (start >= end) throw new NumberFormatException("empty String");
        int index = start;
        boolean negative = false;
        char first = s.charAt(index);
        if (first == '+' || first == '-') {
            negative = first == '-';
            index++;
        }
        if (startsWithAt(s, index, "NaN")) return NaN;
        if (startsWithAt(s, index, "Infinity")) {
            return negative ? NEGATIVE_INFINITY : POSITIVE_INFINITY;
        }
        boolean any = false;
        double value = 0.0d;
        while (index < end) {
            char c = s.charAt(index);
            if (c < '0' || c > '9') break;
            value = value * 10.0d + (c - '0');
            index++;
            any = true;
        }
        if (index < end && s.charAt(index) == '.') {
            index++;
            double factor = 0.1d;
            while (index < end) {
                char c = s.charAt(index);
                if (c < '0' || c > '9') break;
                value += (c - '0') * factor;
                factor *= 0.1d;
                index++;
                any = true;
            }
        }
        if (!any) throw new NumberFormatException("Invalid double: " + s);
        int exponent = 0;
        boolean exponentNegative = false;
        if (index < end && (s.charAt(index) == 'e' || s.charAt(index) == 'E')) {
            index++;
            if (index < end && (s.charAt(index) == '+' || s.charAt(index) == '-')) {
                exponentNegative = s.charAt(index) == '-';
                index++;
            }
            int digits = 0;
            while (index < end) {
                char c = s.charAt(index);
                if (c < '0' || c > '9') break;
                exponent = exponent * 10 + (c - '0');
                index++;
                digits++;
            }
            if (digits == 0) throw new NumberFormatException("Invalid double: " + s);
        }
        if (index != end) throw new NumberFormatException("Invalid double: " + s);
        if (exponentNegative) exponent = -exponent;
        if (exponent != 0) value *= Math.pow(10.0d, exponent);
        return negative ? -value : value;
    }

    public static boolean isNaN(double v) {
        return v != v;
    }

    public static boolean isInfinite(double v) {
        return v == POSITIVE_INFINITY || v == NEGATIVE_INFINITY;
    }

    public static boolean isFinite(double d) {
        return !isNaN(d) && !isInfinite(d);
    }

    public static int compare(double a, double b) {
        if (a < b) return -1;
        if (a > b) return 1;
        long aBits = doubleToRawLongBits(a);
        long bBits = doubleToRawLongBits(b);
        return aBits == bBits ? 0 : (aBits < bBits ? -1 : 1);
    }

    public static native long doubleToRawLongBits(double value);

    public static native double longBitsToDouble(long bits);

    public static String toString(double d) {
        return new StringBuilder().append(d).toString();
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
        return (float) value;
    }

    @Override
    public double doubleValue() {
        return value;
    }

    public boolean isNaN() {
        return isNaN(value);
    }

    public boolean isInfinite() {
        return isInfinite(value);
    }

    @Override
    public int compareTo(Double another) {
        return compare(value, another.value);
    }

    @Override
    public boolean equals(Object obj) {
        return (obj instanceof Double)
                && doubleToRawLongBits(((Double) obj).value)
                        == doubleToRawLongBits(value);
    }

    @Override
    public int hashCode() {
        long bits = doubleToRawLongBits(value);
        return (int) (bits ^ (bits >>> 32));
    }

    @Override
    public String toString() {
        return toString(value);
    }
}
