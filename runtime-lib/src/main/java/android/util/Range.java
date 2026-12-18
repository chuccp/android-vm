package android.util;

/**
 * Guest 侧 android.util.Range（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class Range<T> {

    public Range() {
    }

    public Range(java.lang.Comparable a0, java.lang.Comparable a1) {
    }

    public static android.util.Range create(java.lang.Comparable a0, java.lang.Comparable a1) {
        return null;
    }

    public java.lang.Comparable getLower() {
        return null;
    }

    public java.lang.Comparable getUpper() {
        return null;
    }

    public boolean contains(java.lang.Comparable a0) {
        return false;
    }

    public boolean contains(android.util.Range a0) {
        return false;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public java.lang.Comparable clamp(java.lang.Comparable a0) {
        return null;
    }

    public android.util.Range intersect(android.util.Range a0) {
        return null;
    }

    public android.util.Range intersect(java.lang.Comparable a0, java.lang.Comparable a1) {
        return null;
    }

    public android.util.Range extend(android.util.Range a0) {
        return null;
    }

    public android.util.Range extend(java.lang.Comparable a0, java.lang.Comparable a1) {
        return null;
    }

    public android.util.Range extend(java.lang.Comparable a0) {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public int hashCode() {
        return 0;
    }
}
