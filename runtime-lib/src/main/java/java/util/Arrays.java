package java.util;

/**
 * Guest 侧 java.util.Arrays（lib owner）。
 *
 * <p>只保留常用静态面：集合转换、字符串化、排序、拷贝、填充、判等。
 * 数组工具是 app 与 androidx 的通用依赖，缺它会让直跑线在类型解析阶段就以
 * NoClassDefFoundError 中断。
 */
public class Arrays {

    private Arrays() {
    }

    public static <T> List<T> asList(T... a) {
        ArrayList<T> list = new ArrayList<>();
        if (a != null) {
            for (T item : a) list.add(item);
        }
        return list;
    }

    public static String toString(Object[] a) {
        if (a == null) return "null";
        StringBuilder sb = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) {
            if (i > 0) sb.append(", ");
            sb.append(a[i] == a ? "(this array)" : String.valueOf(a[i]));
        }
        return sb.append(']').toString();
    }

    public static int hashCode(Object[] a) {
        if (a == null) return 0;
        int result = 1;
        for (Object element : a) {
            result = 31 * result + (element == null ? 0 : element.hashCode());
        }
        return result;
    }

    public static int binarySearch(int[] a, int key) {
        if (a == null) throw new NullPointerException("a == null");
        int low = 0;
        int high = a.length - 1;
        while (low <= high) {
            int mid = (low + high) >>> 1;
            int value = a[mid];
            if (value < key) low = mid + 1;
            else if (value > key) high = mid - 1;
            else return mid;
        }
        return -(low + 1);
    }

    public static boolean equals(Object[] a, Object[] a2) {
        if (a == a2) return true;
        if (a == null || a2 == null || a.length != a2.length) return false;
        for (int i = 0; i < a.length; i++) {
            Object x = a[i];
            Object y = a2[i];
            if (x == y) continue;
            if (x == null || !x.equals(y)) return false;
        }
        return true;
    }

    public static void sort(Object[] a) {
        sort(a, 0, a == null ? 0 : a.length);
    }

    @SuppressWarnings({"unchecked", "rawtypes"})
    public static void sort(Object[] a, int fromIndex, int toIndex) {
        if (a == null) return;
        int from = Math.max(fromIndex, 0);
        int to = Math.min(toIndex, a.length);
        for (int i = from + 1; i < to; i++) {
            Object key = a[i];
            int j = i - 1;
            while (j >= from && ((Comparable) a[j]).compareTo(key) > 0) {
                a[j + 1] = a[j];
                j--;
            }
            a[j + 1] = key;
        }
    }

    @SuppressWarnings({"unchecked", "rawtypes"})
    public static <T> void sort(T[] a, Comparator<? super T> comparator) {
        if (a == null) return;
        sort(a, 0, a.length, comparator);
    }

    @SuppressWarnings({"unchecked", "rawtypes"})
    public static <T> void sort(T[] a, int fromIndex, int toIndex,
                                Comparator<? super T> comparator) {
        if (a == null) return;
        int from = Math.max(fromIndex, 0);
        int to = Math.min(toIndex, a.length);
        if (comparator == null) {
            sort(a, from, to);
            return;
        }
        for (int i = from + 1; i < to; i++) {
            T key = a[i];
            int j = i - 1;
            while (j >= from && comparator.compare(a[j], key) > 0) {
                a[j + 1] = a[j];
                j--;
            }
            a[j + 1] = key;
        }
    }

    public static <T> T[] copyOf(T[] original, int newLength) {
        if (original == null) return null;
        @SuppressWarnings("unchecked")
        T[] copy = (T[]) java.lang.reflect.Array.newInstance(
                original.getClass().getComponentType(), newLength);
        int count = Math.min(original.length, newLength);
        for (int i = 0; i < count; i++) copy[i] = original[i];
        return copy;
    }

    public static int[] copyOf(int[] original, int newLength) {
        if (original == null) return null;
        int[] copy = new int[newLength];
        for (int i = 0; i < Math.min(original.length, newLength); i++) copy[i] = original[i];
        return copy;
    }

    public static char[] copyOf(char[] original, int newLength) {
        if (original == null) return null;
        char[] copy = new char[newLength];
        for (int i = 0; i < Math.min(original.length, newLength); i++) copy[i] = original[i];
        return copy;
    }

    public static byte[] copyOf(byte[] original, int newLength) {
        if (original == null) return null;
        byte[] copy = new byte[newLength];
        for (int i = 0; i < Math.min(original.length, newLength); i++) copy[i] = original[i];
        return copy;
    }

    public static short[] copyOf(short[] original, int newLength) {
        if (original == null) return null;
        short[] copy = new short[newLength];
        for (int i = 0; i < Math.min(original.length, newLength); i++) copy[i] = original[i];
        return copy;
    }

    public static long[] copyOf(long[] original, int newLength) {
        if (original == null) return null;
        long[] copy = new long[newLength];
        for (int i = 0; i < Math.min(original.length, newLength); i++) copy[i] = original[i];
        return copy;
    }

    public static float[] copyOf(float[] original, int newLength) {
        if (original == null) return null;
        float[] copy = new float[newLength];
        for (int i = 0; i < Math.min(original.length, newLength); i++) copy[i] = original[i];
        return copy;
    }

    public static double[] copyOf(double[] original, int newLength) {
        if (original == null) return null;
        double[] copy = new double[newLength];
        for (int i = 0; i < Math.min(original.length, newLength); i++) copy[i] = original[i];
        return copy;
    }

    public static boolean[] copyOf(boolean[] original, int newLength) {
        if (original == null) return null;
        boolean[] copy = new boolean[newLength];
        for (int i = 0; i < Math.min(original.length, newLength); i++) copy[i] = original[i];
        return copy;
    }

    public static void fill(Object[] a, Object val) {
        if (a == null) return;
        for (int i = 0; i < a.length; i++) a[i] = val;
    }

    public static void fill(int[] a, int val) {
        if (a == null) return;
        for (int i = 0; i < a.length; i++) a[i] = val;
    }

    // ---- 其余基本类型重载（AOSP Arrays 同形）----
    // 缺 float[] 重载会让 androidx ViewDragHelper / Scroller 抛
    // NoSuchMethodError: java.util.Arrays.fill([FF)V，整条触摸分发失败，
    // 侧滑抽屉因此永远打不开。

    public static void fill(float[] a, float val) {
        if (a == null) return;
        for (int i = 0; i < a.length; i++) a[i] = val;
    }

    public static void fill(long[] a, long val) {
        if (a == null) return;
        for (int i = 0; i < a.length; i++) a[i] = val;
    }

    public static void fill(double[] a, double val) {
        if (a == null) return;
        for (int i = 0; i < a.length; i++) a[i] = val;
    }

    public static void fill(boolean[] a, boolean val) {
        if (a == null) return;
        for (int i = 0; i < a.length; i++) a[i] = val;
    }

    public static void fill(char[] a, char val) {
        if (a == null) return;
        for (int i = 0; i < a.length; i++) a[i] = val;
    }

    public static void fill(byte[] a, byte val) {
        if (a == null) return;
        for (int i = 0; i < a.length; i++) a[i] = val;
    }

    public static void fill(short[] a, short val) {
        if (a == null) return;
        for (int i = 0; i < a.length; i++) a[i] = val;
    }

    public static void fill(int[] a, int fromIndex, int toIndex, int val) {
        if (a == null) return;
        if (fromIndex < 0 || toIndex > a.length || fromIndex > toIndex) {
            throw new IllegalArgumentException("range");
        }
        for (int i = fromIndex; i < toIndex; i++) a[i] = val;
    }

    public static void fill(float[] a, int fromIndex, int toIndex, float val) {
        if (a == null) return;
        if (fromIndex < 0 || toIndex > a.length || fromIndex > toIndex) {
            throw new IllegalArgumentException("range");
        }
        for (int i = fromIndex; i < toIndex; i++) a[i] = val;
    }
}
