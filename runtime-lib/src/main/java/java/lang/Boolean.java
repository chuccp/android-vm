package java.lang;

/**
 * Guest 侧 java.lang.Boolean（lib owner）。
 *
 * <p>值类型由 lib 承载：实例自持 value 字段，TRUE/FALSE 单例与 TYPE 镜像都按
 * AOSP 语义提供（TYPE = boolean.class，dex 侧是 const-class Z）。
 */
public final class Boolean implements Comparable<Boolean> {

    public static final Boolean TRUE = new Boolean(true);

    public static final Boolean FALSE = new Boolean(false);

    public static final Class<Boolean> TYPE = (Class<Boolean>) VmPrimitiveTypes.type('Z');

    private final boolean value;

    public Boolean(boolean value) {
        this.value = value;
    }

    public Boolean(String s) {
        this.value = parseBoolean(s);
    }

    public static Boolean valueOf(boolean b) {
        return b ? TRUE : FALSE;
    }

    public static Boolean valueOf(String s) {
        return parseBoolean(s) ? TRUE : FALSE;
    }

    public static boolean parseBoolean(String s) {
        if (s == null) return false;
        if (s.length() != 4) return false;
        return lower(s.charAt(0)) == 't'
                && lower(s.charAt(1)) == 'r'
                && lower(s.charAt(2)) == 'u'
                && lower(s.charAt(3)) == 'e';
    }

    private static char lower(char c) {
        return c >= 'A' && c <= 'Z' ? (char) (c + 32) : c;
    }

    public boolean booleanValue() {
        return value;
    }

    @Override
    public String toString() {
        return value ? "true" : "false";
    }

    public static String toString(boolean b) {
        return b ? "true" : "false";
    }

    @Override
    public int hashCode() {
        return value ? 1231 : 1237;
    }

    public static int hashCode(boolean value) {
        return value ? 1231 : 1237;
    }

    @Override
    public boolean equals(Object obj) {
        if (obj instanceof Boolean) return ((Boolean) obj).value == value;
        return false;
    }

    @Override
    public int compareTo(Boolean other) {
        return compare(value, other.value);
    }

    public static int compare(boolean x, boolean y) {
        return x == y ? 0 : (x ? 1 : -1);
    }

    public static boolean getBoolean(String name) {
        return false;
    }
}
