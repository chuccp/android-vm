package android.util;

/** Framework-compatible SparseBooleanArray. */
public class SparseBooleanArray implements Cloneable {
    private int[] mKeys;
    private boolean[] mValues;
    private int mSize;

    public SparseBooleanArray() { this(10); }
    public SparseBooleanArray(int initialCapacity) {
        mKeys = new int[initialCapacity];
        mValues = new boolean[initialCapacity];
    }
    @Override
    public SparseBooleanArray clone() {
        try {
            SparseBooleanArray clone = (SparseBooleanArray) super.clone();
            clone.mKeys = mKeys.clone();
            clone.mValues = mValues.clone();
            return clone;
        } catch (CloneNotSupportedException e) {
            throw new AssertionError(e);
        }
    }
    public boolean get(int key) { return get(key, false); }
    public boolean get(int key, boolean valueIfKeyNotFound) {
        int i = ContainerHelpers.binarySearch(mKeys, mSize, key);
        return i < 0 ? valueIfKeyNotFound : mValues[i];
    }
    public void delete(int key) {
        int i = ContainerHelpers.binarySearch(mKeys, mSize, key);
        if (i >= 0) {
            System.arraycopy(mKeys, i + 1, mKeys, i, mSize - i - 1);
            System.arraycopy(mValues, i + 1, mValues, i, mSize - i - 1);
            mSize--;
        }
    }
    public void remove(int key) { delete(key); }
    public void put(int key, boolean value) {
        int i = ContainerHelpers.binarySearch(mKeys, mSize, key);
        if (i >= 0) { mValues[i] = value; return; }
        i = ~i;
        if (mSize >= mKeys.length) {
            int n = Math.max(mSize + 1, mKeys.length * 2);
            int[] nk = new int[n];
            boolean[] nv = new boolean[n];
            System.arraycopy(mKeys, 0, nk, 0, mSize);
            System.arraycopy(mValues, 0, nv, 0, mSize);
            mKeys = nk; mValues = nv;
        }
        System.arraycopy(mKeys, i, mKeys, i + 1, mSize - i);
        System.arraycopy(mValues, i, mValues, i + 1, mSize - i);
        mKeys[i] = key;
        mValues[i] = value;
        mSize++;
    }
    public int size() { return mSize; }
    public void clear() { mSize = 0; }
    public int keyAt(int index) { return mKeys[index]; }
    public boolean valueAt(int index) { return mValues[index]; }
    public void setValueAt(int index, boolean value) { mValues[index] = value; }
    public int indexOfKey(int key) { return ContainerHelpers.binarySearch(mKeys, mSize, key); }
    public int indexOfValue(boolean value) {
        for (int i = 0; i < mSize; i++) if (mValues[i] == value) return i;
        return -1;
    }
    public boolean containsKey(int key) { return ContainerHelpers.binarySearch(mKeys, mSize, key) >= 0; }
    public boolean isEmpty() { return mSize == 0; }

    /** AOSP SparseBooleanArray.append(int, boolean)：键严格递增时尾部追加，否则按 put 覆盖。 */
    public void append(int key, boolean value) {
        if (mSize != 0 && key <= mKeys[mSize - 1]) {
            put(key, value);
            return;
        }
        if (mSize >= mKeys.length) {
            int n = Math.max(mSize + 1, mKeys.length * 2);
            int[] nk = new int[n];
            boolean[] nv = new boolean[n];
            System.arraycopy(mKeys, 0, nk, 0, mSize);
            System.arraycopy(mValues, 0, nv, 0, mSize);
            mKeys = nk;
            mValues = nv;
        }
        mKeys[mSize] = key;
        mValues[mSize] = value;
        mSize++;
    }

    @Override
    public String toString() {
        if (mSize <= 0) return "{}";
        StringBuilder buffer = new StringBuilder(mSize * 28);
        buffer.append('{');
        for (int i = 0; i < mSize; i++) {
            if (i > 0) buffer.append(", ");
            buffer.append(keyAt(i));
            buffer.append('=');
            buffer.append(valueAt(i));
        }
        buffer.append('}');
        return buffer.toString();
    }
}
