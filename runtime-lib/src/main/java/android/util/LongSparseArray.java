package android.util;

/** Framework-compatible LongSparseArray with sorted keys. */
public class LongSparseArray<E> implements Cloneable {
    private long[] mKeys;
    private Object[] mValues;
    private int mSize;

    public LongSparseArray() { this(10); }
    public LongSparseArray(int initialCapacity) {
        if (initialCapacity == 0) {
            mKeys = new long[0];
            mValues = new Object[0];
        } else {
            mKeys = new long[initialCapacity];
            mValues = new Object[initialCapacity];
        }
    }

    @Override
    @SuppressWarnings("unchecked")
    public LongSparseArray<E> clone() {
        try {
            LongSparseArray<E> clone = (LongSparseArray<E>) super.clone();
            clone.mKeys = mKeys.clone();
            clone.mValues = mValues.clone();
            return clone;
        } catch (CloneNotSupportedException e) {
            throw new AssertionError(e);
        }
    }

    public E get(long key) { return get(key, null); }
    @SuppressWarnings("unchecked")
    public E get(long key, E valueIfKeyNotFound) {
        int i = ContainerHelpers.binarySearch(mKeys, mSize, key);
        if (i < 0 || i >= mSize || mValues[i] == DELETED) return valueIfKeyNotFound;
        return (E) mValues[i];
    }
    private static final Object DELETED = new Object();

    public void delete(long key) {
        int i = ContainerHelpers.binarySearch(mKeys, mSize, key);
        if (i >= 0 && i < mSize && mValues[i] != DELETED) {
            mValues[i] = DELETED;
        }
    }
    public void remove(long key) { delete(key); }
    public void removeAt(int index) {
        if (index < mSize && mValues[index] != DELETED) mValues[index] = DELETED;
    }
    public void removeAtRange(int index, int size) {
        int end = Math.min(mSize, index + size);
        for (int i = index; i < end; i++) removeAt(i);
    }
    private void gc() {
        int n = mSize;
        int o = 0;
        long[] keys = mKeys;
        Object[] values = mValues;
        for (int i = 0; i < n; i++) {
            Object val = values[i];
            if (val != DELETED) {
                keys[o] = keys[i];
                values[o] = val;
                i = i;
                o++;
            }
        }
        for (int i = o; i < n; i++) values[i] = null;
        mSize = o;
    }
    public void put(long key, E value) {
        int i = ContainerHelpers.binarySearch(mKeys, mSize, key);
        if (i >= 0) { mValues[i] = value; return; }
        i = ~i;
        if (i < mSize && mValues[i] == DELETED) {
            mKeys[i] = key;
            mValues[i] = value;
            return;
        }
        if (mSize >= mKeys.length) {
            gc();
            i = ~ContainerHelpers.binarySearch(mKeys, mSize, key);
            int n = mSize + 1;
            long[] nk = new long[n];
            Object[] nv = new Object[n];
            System.arraycopy(mKeys, 0, nk, 0, i);
            System.arraycopy(mKeys, i, nk, i + 1, mSize - i);
            System.arraycopy(mValues, 0, nv, 0, i);
            System.arraycopy(mValues, i, nv, i + 1, mSize - i);
            mKeys = nk; mValues = nv;
        } else {
            System.arraycopy(mKeys, i, mKeys, i + 1, mSize - i);
            System.arraycopy(mValues, i, mValues, i + 1, mSize - i);
        }
        mKeys[i] = key;
        mValues[i] = value;
        mSize++;
    }
    public int size() { return mSize; }
    public long keyAt(int index) { return mKeys[index]; }
    @SuppressWarnings("unchecked")
    public E valueAt(int index) { return (E) mValues[index]; }
    public void setValueAt(int index, E value) { mValues[index] = value; }
    public int indexOfKey(long key) { return ContainerHelpers.binarySearch(mKeys, mSize, key); }
    public int indexOfValue(E value) {
        for (int i = 0; i < mSize; i++) if (mValues[i] == value) return i;
        return -1;
    }
    public void clear() {
        int n = mSize;
        for (int i = 0; i < n; i++) mValues[i] = null;
        mSize = 0;
    }
    public boolean containsKey(long key) { return indexOfKey(key) >= 0; }
    public boolean isEmpty() { return size() == 0; }
    public void append(long key, E value) {
        if (mSize != 0 && key <= mKeys[mSize - 1]) { put(key, value); return; }
        if (mSize >= mKeys.length) gc();
        if (mSize >= mKeys.length) {
            int n = mSize + 1;
            long[] nk = new long[n];
            Object[] nv = new Object[n];
            System.arraycopy(mKeys, 0, nk, 0, mSize);
            System.arraycopy(mValues, 0, nv, 0, mSize);
            mKeys = nk; mValues = nv;
        }
        mKeys[mSize] = key;
        mValues[mSize] = value;
        mSize++;
    }
    @Override public String toString() {
        if (size() <= 0) return "{}";
        StringBuilder buffer = new StringBuilder(mSize * 28);
        buffer.append('{');
        for (int i = 0; i < mSize; i++) {
            if (i > 0) buffer.append(", ");
            buffer.append(keyAt(i)).append('=').append(valueAt(i));
        }
        buffer.append('}');
        return buffer.toString();
    }
}
