package java.lang;

/**
 * Guest 侧 java.lang.Math（lib owner）。
 *
 * <p>VM 侧没有 libm 可用，这里用纯 Java 算法给出常用面：绝对值/最值/取整/开方、
 * 幂与指数/对数、三角函数（带区间归约的 Taylor 展开）、随机数与角度换算。
 * 精度足以支撑 UI 计算，不声明与宿主 libm 位级一致。
 */
public final class Math {

    public static final double E = 2.718281828459045;

    public static final double PI = 3.141592653589793;

    private Math() {
    }

    public static int abs(int value) {
        return value < 0 ? -value : value;
    }

    public static long abs(long value) {
        return value < 0 ? -value : value;
    }

    public static float abs(float value) {
        return value < 0 ? -value : value;
    }

    public static double abs(double value) {
        return value < 0 ? -value : value;
    }

    public static int max(int a, int b) {
        return a >= b ? a : b;
    }

    public static long max(long a, long b) {
        return a >= b ? a : b;
    }

    public static float max(float a, float b) {
        return a >= b ? a : b;
    }

    public static double max(double a, double b) {
        return a >= b ? a : b;
    }

    public static int min(int a, int b) {
        return a <= b ? a : b;
    }

    public static long min(long a, long b) {
        return a <= b ? a : b;
    }

    public static float min(float a, float b) {
        return a <= b ? a : b;
    }

    public static double min(double a, double b) {
        return a <= b ? a : b;
    }

    public static int signum(int value) {
        return value < 0 ? -1 : (value == 0 ? 0 : 1);
    }

    public static double signum(double value) {
        if (value != value) return value;
        return value < 0.0 ? -1.0 : (value == 0.0 ? 0.0 : 1.0);
    }

    public static double floor(double value) {
        double truncated = (long) value;
        if (value < 0.0 && truncated != value) truncated -= 1.0;
        return truncated;
    }

    public static double ceil(double value) {
        double truncated = (long) value;
        if (value > 0.0 && truncated != value) truncated += 1.0;
        return truncated;
    }

    public static double rint(double value) {
        return floor(value + 0.5);
    }

    public static long round(double value) {
        return (long) floor(value + 0.5);
    }

    public static int round(float value) {
        return (int) floor((double) value + 0.5);
    }

    public static double sqrt(double value) {
        if (value != value || value < 0.0) return 0.0 / 0.0;
        if (value == 0.0) return 0.0;
        double guess = value > 1.0 ? value : 1.0;
        for (int i = 0; i < 40; i++) {
            guess = 0.5 * (guess + value / guess);
        }
        return guess;
    }

    public static double exp(double value) {
        // 归约到 [-ln2/2, ln2/2] 后做 Taylor，再按 2 的幂还原。
        final double ln2 = 0.6931471805599453;
        int k = 0;
        while (value > ln2 / 2) {
            value -= ln2;
            k++;
        }
        while (value < -ln2 / 2) {
            value += ln2;
            k--;
        }
        double term = 1.0;
        double sum = 1.0;
        for (int i = 1; i < 24; i++) {
            term = term * value / i;
            sum += term;
        }
        double scale = 1.0;
        if (k > 0) {
            for (int i = 0; i < k; i++) scale *= 2.0;
            return sum * scale;
        }
        for (int i = 0; i < -k; i++) scale *= 2.0;
        return sum / scale;
    }

    public static double log(double value) {
        if (value != value || value <= 0.0) return 0.0 / 0.0;
        int exponent = 0;
        while (value > 2.0) {
            value /= 2.0;
            exponent++;
        }
        while (value < 0.5) {
            value *= 2.0;
            exponent--;
        }
        // ln(x) = 2 * atanh((x-1)/(x+1))
        double z = (value - 1.0) / (value + 1.0);
        double z2 = z * z;
        double term = z;
        double sum = z;
        for (int i = 3; i < 40; i += 2) {
            term *= z2;
            sum += term / i;
        }
        return 2.0 * sum + exponent * 0.6931471805599453;
    }

    public static double log10(double value) {
        return log(value) / 2.302585092994046;
    }

    public static double pow(double base, double exponent) {
        if (exponent == 0.0) return 1.0;
        if (exponent == 1.0) return base;
        long whole = (long) exponent;
        if ((double) whole == exponent) {
            double result = 1.0;
            double factor = base;
            long power = whole < 0 ? -whole : whole;
            while (power > 0) {
                if ((power & 1L) != 0) result *= factor;
                factor *= factor;
                power >>= 1;
            }
            return whole < 0 ? 1.0 / result : result;
        }
        return exp(exponent * log(base));
    }

    public static double hypot(double x, double y) {
        return sqrt(x * x + y * y);
    }

    public static double toRadians(double degrees) {
        return degrees * 0.017453292519943295;
    }

    public static double toDegrees(double radians) {
        return radians * 57.29577951308232;
    }

    public static double sin(double value) {
        double x = remainder2Pi(value);
        double term = x;
        double sum = x;
        double x2 = x * x;
        for (int i = 1; i < 12; i++) {
            term *= -x2 / ((2 * i) * (2 * i + 1));
            sum += term;
        }
        return sum;
    }

    public static double cos(double value) {
        double x = remainder2Pi(value);
        double term = 1.0;
        double sum = 1.0;
        double x2 = x * x;
        for (int i = 1; i < 12; i++) {
            term *= -x2 / ((2 * i - 1) * (2 * i));
            sum += term;
        }
        return sum;
    }

    public static double tan(double value) {
        return sin(value) / cos(value);
    }

    public static double atan(double value) {
        boolean negative = value < 0.0;
        double x = negative ? -value : value;
        if (x > 1.0) x = 1.0 / x;
        double x2 = x * x;
        double term = x;
        double sum = x;
        for (int i = 1; i < 40; i++) {
            term *= -x2;
            sum += term / (2 * i + 1);
        }
        double result = (value > 1.0 || value < -1.0) ? (1.5707963267948966 - sum) : sum;
        return negative ? -result : result;
    }

    public static double atan2(double y, double x) {
        if (x > 0.0) return atan(y / x);
        if (x < 0.0 && y >= 0.0) return atan(y / x) + PI;
        if (x < 0.0) return atan(y / x) - PI;
        return y >= 0.0 ? PI / 2 : -PI / 2;
    }

    public static double random() {
        return new java.util.Random().nextDouble();
    }

    public static int addExact(int x, int y) {
        int r = x + y;
        if (((x ^ r) & (y ^ r)) < 0) {
            throw new ArithmeticException("integer overflow");
        }
        return r;
    }

    public static long addExact(long x, long y) {
        long r = x + y;
        if (((x ^ r) & (y ^ r)) < 0) {
            throw new ArithmeticException("long overflow");
        }
        return r;
    }

    public static int multiplyExact(int x, int y) {
        long r = (long) x * (long) y;
        if (r < Integer.MIN_VALUE || r > Integer.MAX_VALUE) {
            throw new ArithmeticException("integer overflow");
        }
        return (int) r;
    }

    public static long multiplyExact(long x, long y) {
        if (x == 0 || y == 0) return 0;
        long r = x * y;
        if (r / x != y) {
            throw new ArithmeticException("long overflow");
        }
        return r;
    }

    private static double remainder2Pi(double value) {
        double twoPi = 6.283185307179586;
        double wrapped = value - floor(value / twoPi) * twoPi;
        return wrapped > PI ? wrapped - twoPi : wrapped;
    }
}
