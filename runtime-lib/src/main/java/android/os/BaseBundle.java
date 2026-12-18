package android.os;

/**
 * Guest 侧 android.os.BaseBundle（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class BaseBundle {

    public BaseBundle() {
    }

    public int size() {
        return 0;
    }

    public boolean isEmpty() {
        return false;
    }

    public void clear() {
    }

    public boolean containsKey(java.lang.String a0) {
        return false;
    }

    public java.lang.Object get(java.lang.String a0) {
        return null;
    }

    public void remove(java.lang.String a0) {
    }

    public void putAll(android.os.PersistableBundle a0) {
    }

    public java.util.Set keySet() {
        return null;
    }

    public void putBoolean(java.lang.String a0, boolean a1) {
    }

    public void putInt(java.lang.String a0, int a1) {
    }

    public void putLong(java.lang.String a0, long a1) {
    }

    public void putDouble(java.lang.String a0, double a1) {
    }

    public void putString(java.lang.String a0, java.lang.String a1) {
    }

    public void putBooleanArray(java.lang.String a0, boolean[] a1) {
    }

    public void putIntArray(java.lang.String a0, int[] a1) {
    }

    public void putLongArray(java.lang.String a0, long[] a1) {
    }

    public void putDoubleArray(java.lang.String a0, double[] a1) {
    }

    public void putStringArray(java.lang.String a0, java.lang.String[] a1) {
    }

    public boolean getBoolean(java.lang.String a0) {
        return false;
    }

    public boolean getBoolean(java.lang.String a0, boolean a1) {
        return false;
    }

    public int getInt(java.lang.String a0) {
        return 0;
    }

    public int getInt(java.lang.String a0, int a1) {
        return 0;
    }

    public long getLong(java.lang.String a0) {
        return 0L;
    }

    public long getLong(java.lang.String a0, long a1) {
        return 0L;
    }

    public double getDouble(java.lang.String a0) {
        return 0.0;
    }

    public double getDouble(java.lang.String a0, double a1) {
        return 0.0;
    }

    public java.lang.String getString(java.lang.String a0) {
        return null;
    }

    public java.lang.String getString(java.lang.String a0, java.lang.String a1) {
        return null;
    }

    public boolean[] getBooleanArray(java.lang.String a0) {
        return null;
    }

    public int[] getIntArray(java.lang.String a0) {
        return null;
    }

    public long[] getLongArray(java.lang.String a0) {
        return null;
    }

    public double[] getDoubleArray(java.lang.String a0) {
        return null;
    }

    public java.lang.String[] getStringArray(java.lang.String a0) {
        return null;
    }
}
