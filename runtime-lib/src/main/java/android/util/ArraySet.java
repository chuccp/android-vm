package android.util;

/**
 * Guest 侧 android.util.ArraySet（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class ArraySet<E> implements java.util.Collection {

    public ArraySet() {
    }

    public ArraySet(int a0) {
    }

    public ArraySet(android.util.ArraySet a0) {
    }

    public ArraySet(java.util.Collection a0) {
    }

    public ArraySet(java.lang.Object[] a0) {
    }

    public void clear() {
    }

    public void ensureCapacity(int a0) {
    }

    public boolean contains(java.lang.Object a0) {
        return false;
    }

    public int indexOf(java.lang.Object a0) {
        return 0;
    }

    public java.lang.Object valueAt(int a0) {
        return null;
    }

    public boolean isEmpty() {
        return false;
    }

    public boolean add(java.lang.Object a0) {
        return false;
    }

    public void addAll(android.util.ArraySet a0) {
    }

    public boolean remove(java.lang.Object a0) {
        return false;
    }

    public java.lang.Object removeAt(int a0) {
        return null;
    }

    public boolean removeAll(android.util.ArraySet a0) {
        return false;
    }

    public boolean removeIf(java.util.function.Predicate a0) {
        return false;
    }

    public int size() {
        return 0;
    }

    public void forEach(java.util.function.Consumer a0) {
    }

    public java.lang.Object[] toArray() {
        return null;
    }

    public java.lang.Object[] toArray(java.lang.Object[] a0) {
        return null;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public int hashCode() {
        return 0;
    }

    public java.lang.String toString() {
        return null;
    }

    public java.util.Iterator iterator() {
        return null;
    }

    public boolean containsAll(java.util.Collection a0) {
        return false;
    }

    public boolean addAll(java.util.Collection a0) {
        return false;
    }

    public boolean removeAll(java.util.Collection a0) {
        return false;
    }

    public boolean retainAll(java.util.Collection a0) {
        return false;
    }
}
