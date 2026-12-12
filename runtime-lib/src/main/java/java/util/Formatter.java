package java.util;

/**
 * Guest 侧 java.util.Formatter（lib owner）。
 *
 * <p>这是 {@code String.format} 的语义核：AOSP/OpenJDK 的实现形态是
 * {@code new Formatter().format(fmt, args).toString()}。lib 没有本类时它只能
 * 借宿主反射类，而 guest 自己 new 出来的实例没有宿主 handle，调用必失败
 * （"no host object handle for java.util.Formatter.format"），所以这里给出
 * guest 原生实现，不走反射桥。
 *
 * <p>覆盖面：{@code %[index$][flags][width][.precision]conversion}，conversion
 * 支持 b B h H s S c C d o x X e E f g G n %。flags 支持 - 0 + 空格 , ( # <。
 * Appendable / Closeable / Flushable 形态（写入外部 Appendable）不提供。
 */
public final class Formatter {

    private static final Object[] EMPTY = new Object[0];

    private final StringBuilder out = new StringBuilder();

    private Locale locale;

    public Formatter() {}

    public Formatter(Locale locale) {
        this.locale = locale;
    }

    public Formatter format(String format, Object... args) {
        appendFormat(format, args);
        return this;
    }

    public Formatter format(Locale locale, String format, Object... args) {
        this.locale = locale;
        appendFormat(format, args);
        return this;
    }

    public Locale locale() {
        return locale;
    }

    @Override
    public String toString() {
        return out.toString();
    }

    // ---- 格式化主循环 ----

    private void appendFormat(String f, Object[] args) {
        if (f == null) throw new NullPointerException("format");
        Object[] a = args == null ? EMPTY : args;
        int n = f.length();
        int i = 0;
        int next = 0;
        int last = -1;
        while (i < n) {
            char c = f.charAt(i);
            if (c != '%') {
                out.append(c);
                i++;
                continue;
            }
            i++;
            if (i >= n) throw new IllegalArgumentException("truncated format specifier");
            char head = f.charAt(i);
            if (head == '%') {
                out.append('%');
                i++;
                continue;
            }
            if (head == 'n') {
                out.append('\n');
                i++;
                continue;
            }
            // 显式参数下标 n$
            int explicit = -1;
            int save = i;
            int value = 0;
            int digits = 0;
            while (i < n && isDigit(f.charAt(i))) {
                value = value * 10 + (f.charAt(i) - '0');
                i++;
                digits++;
            }
            if (digits > 0 && i < n && f.charAt(i) == '$') {
                explicit = value - 1;
                i++;
            } else {
                i = save;
            }
            // flags
            boolean left = false;
            boolean zero = false;
            boolean plus = false;
            boolean space = false;
            boolean group = false;
            boolean paren = false;
            boolean alt = false;
            boolean relative = false;
            while (i < n) {
                char fc = f.charAt(i);
                if (fc == '-') left = true;
                else if (fc == '0') zero = true;
                else if (fc == '+') plus = true;
                else if (fc == ' ') space = true;
                else if (fc == ',') group = true;
                else if (fc == '(') paren = true;
                else if (fc == '#') alt = true;
                else if (fc == '<') relative = true;
                else break;
                i++;
            }
            // width
            int width = 0;
            while (i < n && isDigit(f.charAt(i))) {
                width = width * 10 + (f.charAt(i) - '0');
                i++;
            }
            // precision
            int precision = -1;
            if (i < n && f.charAt(i) == '.') {
                i++;
                precision = 0;
                while (i < n && isDigit(f.charAt(i))) {
                    precision = precision * 10 + (f.charAt(i) - '0');
                    i++;
                }
            }
            if (i >= n) throw new IllegalArgumentException("truncated format specifier");
            char conv = f.charAt(i);
            i++;

            int index;
            if (relative) {
                if (last < 0) throw new IllegalArgumentException("no previous argument for '<'");
                index = last;
            } else if (explicit >= 0) {
                index = explicit;
            } else {
                index = next++;
            }
            last = index;
            Object arg = index >= 0 && index < a.length ? a[index] : null;

            if (conv == 'd' || conv == 'o' || conv == 'x' || conv == 'X' || conv == 'e'
                    || conv == 'E' || conv == 'f' || conv == 'g' || conv == 'G') {
                emitNumber(arg, conv, precision, plus, space, paren, group, alt,
                           zero && !left, width);
                continue;
            }

            String text;
            if (conv == 's' || conv == 'S') {
                text = arg == null ? "null" : arg.toString();
                if (precision >= 0 && text.length() > precision) text = head(text, precision);
                if (conv == 'S') text = up(text);
            } else if (conv == 'b' || conv == 'B') {
                if (arg == null) text = "false";
                else if (arg instanceof Boolean) text = arg.toString();
                else text = "true";
                if (conv == 'B') text = up(text);
            } else if (conv == 'c' || conv == 'C') {
                if (arg == null) {
                    text = "null";
                } else {
                    char ch;
                    if (arg instanceof String || arg instanceof Character) {
                        String cs = arg.toString();
                        ch = cs.length() > 0 ? cs.charAt(0) : '?';
                    } else {
                        ch = (char) asLong(arg);
                    }
                    if (conv == 'C') ch = up(ch);
                    text = ch(ch);
                }
            } else if (conv == 'h' || conv == 'H') {
                if (arg == null) {
                    text = "null";
                } else {
                    StringBuilder hx = new StringBuilder();
                    digitsInto(hx, arg.hashCode() & 0xffffffffL, 16, conv == 'H', false);
                    text = hx.toString();
                }
            } else {
                throw new IllegalArgumentException("unknown format conversion: " + conv);
            }
            int padCount = width > text.length() ? width - text.length() : 0;
            if (!left) for (int k = 0; k < padCount; k++) out.append(' ');
            out.append(text);
            if (left) for (int k = 0; k < padCount; k++) out.append(' ');
        }
    }

    // ---- 数值面 ----

    private void emitNumber(Object arg, char conv, int precision, boolean plus, boolean space,
                            boolean paren, boolean group, boolean alt, boolean zero, int width) {
        StringBuilder cell = new StringBuilder();
        boolean neg = false;
        String prefix = "";
        if (conv == 'd' || conv == 'o' || conv == 'x' || conv == 'X') {
            long v = asLong(arg);
            neg = v < 0;
            long abs = neg ? -v : v;
            if (conv == 'd') {
                digitsInto(cell, abs, 10, false, group);
            } else if (conv == 'o') {
                digitsInto(cell, abs, 8, false, false);
                if (alt && abs != 0) prefix = "0";
            } else {
                digitsInto(cell, abs, 16, conv == 'X', false);
                if (alt && abs != 0) prefix = conv == 'X' ? "0X" : "0x";
            }
        } else {
            double d = asDouble(arg);
            if (d < 0) {
                neg = true;
                d = -d;
            }
            if (conv == 'f') fixedInto(cell, d, precision < 0 ? 6 : precision, group);
            else if (conv == 'e' || conv == 'E') sciInto(cell, d, precision < 0 ? 6 : precision, conv == 'E');
            else generalInto(cell, d, precision < 0 ? 6 : precision, conv == 'G');
        }
        String sign;
        if (neg) sign = paren ? "(" : "-";
        else if (plus) sign = "+";
        else if (space) sign = " ";
        else sign = "";
        String body = cell.toString();
        int len = sign.length() + prefix.length() + body.length();
        int padCount = width > len ? width - len : 0;
        if (!zero) for (int k = 0; k < padCount; k++) out.append(' ');
        out.append(sign);
        out.append(prefix);
        if (zero) for (int k = 0; k < padCount; k++) out.append('0');
        out.append(body);
        if (paren && neg) out.append(')');
    }

    /** 无符号数字串（十进制/八进制/十六进制，可选千分位）。 */
    private static void digitsInto(StringBuilder b, long v, int base, boolean upper, boolean group) {
        if (v == 0) {
            b.append('0');
            return;
        }
        char[] buf = new char[32];
        int p = buf.length;
        int n = 0;
        while (v > 0) {
            int d = (int) (v % base);
            char c = d < 10 ? (char) ('0' + d) : (char) ((upper ? 'A' : 'a') + (d - 10));
            buf[--p] = c;
            v /= base;
            n++;
            if (group && n % 3 == 0 && v > 0) buf[--p] = ',';
        }
        b.append(buf, p, buf.length - p);
    }

    private static void fixedInto(StringBuilder b, double d, int precision, boolean group) {
        if (d != d) {
            b.append("NaN");
            return;
        }
        if (d * 0 != 0) {
            b.append("Infinity");
            return;
        }
        long scale = 1;
        for (int k = 0; k < precision; k++) scale *= 10;
        double scaled = d * (double) scale;
        if (scaled >= 9.2e18) {
            digitsInto(b, (long) d, 10, false, group);
            return;
        }
        long rounded = (long) (scaled + 0.5);
        long ip = rounded / scale;
        long fp = rounded % scale;
        digitsInto(b, ip, 10, false, group);
        if (precision > 0) {
            b.append('.');
            long t = fp;
            int fd = 1;
            while (t > 0) {
                t /= 10;
                fd++;
            }
            for (int k = fd; k < precision; k++) b.append('0');
            if (fp != 0) digitsInto(b, fp, 10, false, false);
        }
    }

    private static void sciInto(StringBuilder b, double d, int precision, boolean upper) {
        if (d != d) {
            b.append(upper ? "NAN" : "NaN");
            return;
        }
        if (d * 0 != 0) {
            b.append(upper ? "INFINITY" : "Infinity");
            return;
        }
        int exp = 0;
        if (d != 0) {
            while (d >= 10.0) {
                d /= 10.0;
                exp++;
            }
            while (d < 1.0) {
                d *= 10.0;
                exp--;
            }
        }
        long scale = 1;
        for (int k = 0; k < precision; k++) scale *= 10;
        long rounded = (long) (d * (double) scale + 0.5);
        if (rounded >= 10 * scale) {
            rounded /= 10;
            exp++;
        }
        long ip = rounded / scale;
        long fp = rounded % scale;
        digitsInto(b, ip, 10, false, false);
        if (precision > 0) {
            b.append('.');
            long t = fp;
            int fd = 1;
            while (t > 0) {
                t /= 10;
                fd++;
            }
            for (int k = fd; k < precision; k++) b.append('0');
            if (fp != 0) digitsInto(b, fp, 10, false, false);
        }
        b.append(upper ? 'E' : 'e');
        if (exp < 0) {
            b.append('-');
            exp = -exp;
        } else {
            b.append('+');
        }
        if (exp < 10) b.append('0');
        digitsInto(b, exp, 10, false, false);
    }

    private static void generalInto(StringBuilder b, double d, int precision, boolean upper) {
        if (d != d) {
            b.append(upper ? "NAN" : "NaN");
            return;
        }
        if (d * 0 != 0) {
            b.append(upper ? "INFINITY" : "Infinity");
            return;
        }
        int p = precision <= 0 ? 1 : precision;
        int exp = 0;
        double t = d;
        if (t != 0) {
            while (t >= 10.0) {
                t /= 10.0;
                exp++;
            }
            while (t < 1.0) {
                t *= 10.0;
                exp--;
            }
        }
        if (exp < -4 || exp >= p) sciInto(b, d, p - 1, upper);
        else fixedInto(b, d, p - 1 - exp, false);
    }

    // ---- 参数取值 ----

    // 值类型由 lib 承载（java.lang.Integer/Long），直接走 Number 取值面。
    private static long asLong(Object v) {
        if (v == null) return 0L;
        if (v instanceof Integer) return (long) ((Integer) v).intValue();
        if (v instanceof Long) return ((Long) v).longValue();
        if (v instanceof Number) return ((Number) v).longValue();
        String s = v.toString();
        if ("true".equals(s)) return 1L;
        if ("false".equals(s)) return 0L;
        return parseLong(s);
    }

    private static double asDouble(Object v) {
        if (v == null) return 0.0;
        if (v instanceof Integer) return (double) ((Integer) v).intValue();
        if (v instanceof Long) return (double) ((Long) v).longValue();
        if (v instanceof Number) return ((Number) v).doubleValue();
        return parseDouble(v.toString());
    }

    private static long parseLong(String s) {
        if (s == null) return 0L;
        int n = s.length();
        int i = 0;
        while (i < n && s.charAt(i) == ' ') i++;
        boolean neg = false;
        if (i < n && (s.charAt(i) == '-' || s.charAt(i) == '+')) {
            neg = s.charAt(i) == '-';
            i++;
        }
        long value = 0L;
        boolean any = false;
        while (i < n) {
            char c = s.charAt(i);
            if (!isDigit(c)) break;
            value = value * 10L + (long) (c - '0');
            any = true;
            i++;
        }
        if (!any) return (long) parseDouble(s);
        return neg ? -value : value;
    }

    private static double parseDouble(String s) {
        if (s == null) return 0.0;
        int n = s.length();
        int i = 0;
        while (i < n && s.charAt(i) == ' ') i++;
        boolean neg = false;
        if (i < n && (s.charAt(i) == '-' || s.charAt(i) == '+')) {
            neg = s.charAt(i) == '-';
            i++;
        }
        if (i < n) {
            char c = s.charAt(i);
            if (c == 'N' || c == 'n') return 0.0 / 0.0;
            if (c == 'I' || c == 'i') return neg ? -1.0 / 0.0 : 1.0 / 0.0;
        }
        double value = 0.0;
        boolean any = false;
        while (i < n && isDigit(s.charAt(i))) {
            value = value * 10.0 + (double) (s.charAt(i) - '0');
            any = true;
            i++;
        }
        if (i < n && s.charAt(i) == '.') {
            i++;
            double frac = 0.0;
            double scale = 1.0;
            while (i < n && isDigit(s.charAt(i))) {
                frac = frac * 10.0 + (double) (s.charAt(i) - '0');
                scale *= 10.0;
                any = true;
                i++;
            }
            value += frac / scale;
        }
        if (i < n && (s.charAt(i) == 'e' || s.charAt(i) == 'E')) {
            i++;
            boolean eneg = false;
            if (i < n && (s.charAt(i) == '-' || s.charAt(i) == '+')) {
                eneg = s.charAt(i) == '-';
                i++;
            }
            int exp = 0;
            while (i < n && isDigit(s.charAt(i))) {
                exp = exp * 10 + (s.charAt(i) - '0');
                i++;
            }
            for (int k = 0; k < exp; k++) {
                if (eneg) value /= 10.0;
                else value *= 10.0;
            }
        }
        if (!any) return 0.0;
        return neg ? -value : value;
    }

    // ---- 字符工具 ----

    private static boolean isDigit(char c) {
        return c >= '0' && c <= '9';
    }

    private static char up(char c) {
        return c >= 'a' && c <= 'z' ? (char) (c - 32) : c;
    }

    private static String up(String s) {
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < s.length(); i++) b.append(up(s.charAt(i)));
        return b.toString();
    }

    private static String head(String s, int n) {
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < n; i++) b.append(s.charAt(i));
        return b.toString();
    }

    private static String ch(char c) {
        StringBuilder b = new StringBuilder(1);
        b.append(c);
        return b.toString();
    }
}
