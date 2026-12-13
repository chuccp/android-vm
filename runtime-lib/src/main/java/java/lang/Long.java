package java.lang;

/**
 * Guest 侧 java.lang.Long（lib owner），与 Integer 同一口径：值类型由 lib 承载。
 */
public final class Long extends Number implements Comparable<Long> {

    private static final long serialVersionUID = 4290774380558885855L;

    public static final long MIN_VALUE = 0x8000000000000000L;
    public static final long MAX_VALUE = 0x7fffffffffffffffL;
    public static final int SIZE = 64;
    public static final int BYTES = 8;

    public static final Class<Long> TYPE = (Class<Long>) VmPrimitiveTypes.type('J');

    private final long value;

    public Long(long value) {
        this.value = value;
    }

    public Long(String s) {
        this.value = parseLong(s);
    }

    public static Long valueOf(long l) {
        return new Long(l);
    }

    public static Long valueOf(String s) {
        return new Long(parseLong(s));
    }

    public static Long valueOf(String s, int radix) {
        return new Long(parseLong(s, radix));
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
        return (int) value;
    }

    @Override
    public long longValue() {
        return value;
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

    public static String toString(long v) {
        if (v == 0L) return "0";
        if (v == MIN_VALUE) return "-9223372036854775808";
        boolean neg = v < 0;
        long a = neg ? -v : v;
        char[] buf = new char[20];
        int p = buf.length;
        while (a > 0) {
            buf[--p] = (char) ('0' + (int) (a % 10L));
            a /= 10L;
        }
        if (neg) buf[--p] = '-';
        return new StringBuilder().append(buf, p, buf.length - p).toString();
    }

    public static String toHexString(long i) {
        return toUnsignedString(i, 4);
    }

    public static String toOctalString(long i) {
        return toUnsignedString(i, 3);
    }

    public static String toBinaryString(long i) {
        return toUnsignedString(i, 1);
    }

    private static String toUnsignedString(long v, int shift) {
        if (v == 0L) return "0";
        int mask = (1 << shift) - 1;
        char[] buf = new char[64];
        int p = buf.length;
        while (v != 0L) {
            int d = (int) (v & (long) mask);
            buf[--p] = d < 10 ? (char) ('0' + d) : (char) ('a' + (d - 10));
            v = v >>> shift;
        }
        return new StringBuilder().append(buf, p, buf.length - p).toString();
    }

    public static long parseLong(String s) {
        return parseLong(s, 10);
    }

    public static long parseLong(String s, int radix) {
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
        long result = 0L;
        while (i < len) {
            int d = digit(s.charAt(i), radix);
            if (d < 0) throw new NumberFormatException(s);
            result = result * (long) radix + (long) d;
            i++;
        }
        if (neg) result = -result;
        return result;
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
        return (int) (value ^ (value >>> 32));
    }

    public static int hashCode(long value) {
        return (int) (value ^ (value >>> 32));
    }

    @Override
    public boolean equals(Object obj) {
        if (obj instanceof Long) return ((Long) obj).value == value;
        return false;
    }

    @Override
    public int compareTo(Long anotherLong) {
        return compare(value, anotherLong.value);
    }

    public static int compare(long x, long y) {
        return x < y ? -1 : (x == y ? 0 : 1);
    }

    public static long sum(long a, long b) {
        return a + b;
    }

    public static long max(long a, long b) {
        return a >= b ? a : b;
    }

    public static long min(long a, long b) {
        return a <= b ? a : b;
    }

    public static int signum(long i) {
        return i < 0L ? -1 : (i == 0L ? 0 : 1);
    }

    // ---- 位运算面（AOSP Long 同口径；缺 bitCount 会让 RecyclerView 的
    // StableIdKeyProvider/DiffUtil 路径抛 NoSuchMethodError 打断整窗 measure） ----

    public static int bitCount(long i) {
        long v = i;
        int n = 0;
        while (v != 0L) {
            n += (int) (v & 1L);
            v = v >>> 1;
        }
        return n;
    }

    public static int numberOfLeadingZeros(long i) {
        if (i == 0L) return 64;
        int n = 0;
        long v = i;
        while ((v & 0x8000000000000000L) == 0L) {
            n++;
            v = v << 1;
        }
        return n;
    }

    public static int numberOfTrailingZeros(long i) {
        if (i == 0L) return 64;
        int n = 0;
        long v = i;
        while ((v & 1L) == 0L) {
            n++;
            v = v >>> 1;
        }
        return n;
    }

    public static long highestOneBit(long i) {
        return i == 0L ? 0L : (1L << (63 - numberOfLeadingZeros(i)));
    }

    public static long lowestOneBit(long i) {
        return i == 0L ? 0L : (i & -i);
    }

    public static long reverse(long i) {
        long v = i;
        long r = 0L;
        for (int n = 0; n < 64; n++) {
            r = (r << 1) | (v & 1L);
            v = v >>> 1;
        }
        return r;
    }

    public static long reverseBytes(long i) {
        long v = i;
        long r = 0L;
        for (int n = 0; n < 8; n++) {
            r = (r << 8) | (v & 0xFFL);
            v = v >>> 8;
        }
        return r;
    }

    public static long rotateLeft(long i, int distance) {
        int d = distance & 63;
        return d == 0 ? i : ((i << d) | (i >>> (64 - d)));
    }

    public static long rotateRight(long i, int distance) {
        int d = distance & 63;
        return d == 0 ? i : ((i >>> d) | (i << (64 - d)));
    }
}
