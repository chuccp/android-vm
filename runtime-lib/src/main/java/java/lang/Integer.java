package java.lang;

/**
 * Guest 侧 java.lang.Integer（lib owner）。
 *
 * <p>值类型放 lib：实例自持 value 字段，方法由 guest 字节码实现，不借宿主反射类，
 * 也不依赖桥接类的宿主 handle。Number 的取值面（intValue/longValue/floatValue/
 * doubleValue）在这里给出 guest 实现，避免落到 java.lang.Number 的抽象声明上。
 */
public final class Integer extends Number implements Comparable<Integer> {

    private static final long serialVersionUID = 1360826667806852920L;

    public static final int MIN_VALUE = 0x80000000;
    public static final int MAX_VALUE = 0x7fffffff;
    public static final int SIZE = 32;
    public static final int BYTES = 4;

    // primitive 类镜像：dex 侧是 const-class I，VM 的 FindClass 对单字符描述符
    // 走 PrimitiveClass，与 AOSP 的 Integer.TYPE == int.class 同义。
    public static final Class<Integer> TYPE = (Class<Integer>) VmPrimitiveTypes.type('I');

    private final int value;

    public Integer(int value) {
        this.value = value;
    }

    public Integer(String s) {
        this.value = parseInt(s);
    }

    public static Integer valueOf(int i) {
        return new Integer(i);
    }

    public static Integer valueOf(String s) {
        return new Integer(parseInt(s));
    }

    public static Integer valueOf(String s, int radix) {
        return new Integer(parseInt(s, radix));
    }

    @Override
    public byte byteValue() {
        return (byte) value;
    }

    @Override
    public short shortValue() {
        return (short) value;
    }

    @Override
    public int intValue() {
        return value;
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
        return (double) value;
    }

    @Override
    public String toString() {
        return toString(value);
    }

    public static String toString(int i) {
        if (i == 0) return "0";
        if (i == MIN_VALUE) return "-2147483648";
        boolean neg = i < 0;
        int v = neg ? -i : i;
        char[] buf = new char[11];
        int p = buf.length;
        while (v > 0) {
            buf[--p] = (char) ('0' + (v % 10));
            v /= 10;
        }
        if (neg) buf[--p] = '-';
        return new StringBuilder().append(buf, p, buf.length - p).toString();
    }

    public static String toString(int i, int radix) {
        if (radix < 2 || radix > 36) radix = 10;
        if (radix == 10) return toString(i);
        final String digits = "0123456789abcdefghijklmnopqrstuvwxyz";
        long value = i < 0 ? -(long) i : i;
        char[] buf = new char[33];
        int pos = buf.length;
        do {
            buf[--pos] = digits.charAt((int) (value % radix));
            value /= radix;
        } while (value != 0);
        if (i < 0) buf[--pos] = '-';
        return new String(buf, pos, buf.length - pos);
    }

    public static String toHexString(int i) {
        return toUnsignedString(i, 4);
    }

    public static String toOctalString(int i) {
        return toUnsignedString(i, 3);
    }

    public static String toBinaryString(int i) {
        return toUnsignedString(i, 1);
    }

    private static String toUnsignedString(int i, int shift) {
        long v = (long) i & 0xffffffffL;
        if (v == 0) return "0";
        int mask = (1 << shift) - 1;
        char[] buf = new char[64];
        int p = buf.length;
        while (v > 0) {
            int d = (int) (v & mask);
            buf[--p] = d < 10 ? (char) ('0' + d) : (char) ('a' + (d - 10));
            v >>= shift;
        }
        return new StringBuilder().append(buf, p, buf.length - p).toString();
    }

    public static int parseInt(String s) {
        return parseInt(s, 10);
    }

    public static int parseInt(String s, int beginIndex, int endIndex, int radix) {
        if (s == null) throw new NumberFormatException("null");
        if (beginIndex < 0 || endIndex > s.length() || beginIndex > endIndex) {
            throw new NumberFormatException("invalid range");
        }
        return parseInt(s.substring(beginIndex, endIndex), radix);
    }

    public static int parseInt(String s, int radix) {
        if (s == null) throw new NumberFormatException("null");
        if (radix < 2 || radix > 36) throw new NumberFormatException("radix out of range");
        int len = s.length();
        if (len == 0) throw new NumberFormatException("");
        int i = 0;
        boolean neg = false;
        char c0 = s.charAt(0);
        if (c0 == '-') {
            neg = true;
            i++;
        } else if (c0 == '+') {
            i++;
        }
        if (i >= len) throw new NumberFormatException(s);
        long result = 0;
        while (i < len) {
            int d = digit(s.charAt(i), radix);
            if (d < 0) throw new NumberFormatException(s);
            result = result * (long) radix + (long) d;
            i++;
            if (!neg && result > 0xffffffffL) throw new NumberFormatException(s);
        }
        if (neg) result = -result;
        if (result < (long) MIN_VALUE || result > (long) MAX_VALUE) {
            throw new NumberFormatException(s);
        }
        return (int) result;
    }

    private static int digit(char c, int radix) {
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
        else return -1;
        return d < radix ? d : -1;
    }

    @Override
    public int hashCode() {
        return value;
    }

    public static int hashCode(int value) {
        return value;
    }

    @Override
    public boolean equals(Object obj) {
        if (obj instanceof Integer) return ((Integer) obj).value == value;
        return false;
    }

    @Override
    public int compareTo(Integer anotherInteger) {
        return compare(value, anotherInteger.value);
    }

    public static int compare(int x, int y) {
        return x < y ? -1 : (x == y ? 0 : 1);
    }

    public static int sum(int a, int b) {
        return a + b;
    }

    public static int max(int a, int b) {
        return a >= b ? a : b;
    }

    public static int min(int a, int b) {
        return a <= b ? a : b;
    }

    public static int signum(int i) {
        return i < 0 ? -1 : (i == 0 ? 0 : 1);
    }

    public static int bitCount(int i) {
        int n = 0;
        int v = i;
        while (v != 0) {
            n += v & 1;
            v = v >>> 1;
        }
        return n;
    }
}
