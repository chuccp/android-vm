package java.util;

/**
 * Guest-side ArrayList（零宿主依赖）。
 *
 * <p>VM 里 JDK 集合此前一直靠宿主桥接借用；搬进 lib 后 app/lib 的集合语义都在
 * guest 内完成，宿主只剩真正的平台能力（文件/网络/字体等）。
 */
public class ArrayList<E> implements List<E> {
    private Object[] mData;
    private int mSize;

    public ArrayList() {
        mData = new Object[10];
    }

    public ArrayList(int capacity) {
        mData = new Object[capacity < 0 ? 0 : capacity];
    }

    public ArrayList(Collection<? extends E> source) {
        mData = new Object[source.size() + 10];
        addAll(source);
    }

    private void ensureCapacity(int want) {
        if (want <= mData.length) return;
        int next = mData.length == 0 ? 10 : mData.length + (mData.length >> 1);
        if (next < want) next = want;
        Object[] grown = new Object[next];
        for (int i = 0; i < mSize; i++) grown[i] = mData[i];
        mData = grown;
    }

    private void checkIndex(int index) {
        if (index < 0 || index >= mSize) throw new IndexOutOfBoundsException();
    }

    @Override
    public int size() {
        return mSize;
    }

    @Override
    public boolean isEmpty() {
        return mSize == 0;
    }

    @Override
    public boolean contains(Object o) {
        return indexOf(o) >= 0;
    }

    @Override
    public int indexOf(Object o) {
        for (int i = 0; i < mSize; i++) {
            if (o == null ? mData[i] == null : o.equals(mData[i])) return i;
        }
        return -1;
    }

    @Override
    public int lastIndexOf(Object o) {
        for (int i = mSize - 1; i >= 0; i--) {
            if (o == null ? mData[i] == null : o.equals(mData[i])) return i;
        }
        return -1;
    }

    @SuppressWarnings("unchecked")
    @Override
    public E get(int index) {
        checkIndex(index);
        return (E) mData[index];
    }

    @SuppressWarnings("unchecked")
    @Override
    public E set(int index, E element) {
        checkIndex(index);
        Object old = mData[index];
        mData[index] = element;
        return (E) old;
    }

    @Override
    public boolean add(E e) {
        ensureCapacity(mSize + 1);
        mData[mSize++] = e;
        return true;
    }

    @Override
    public void add(int index, E element) {
        if (index < 0 || index > mSize) throw new IndexOutOfBoundsException();
        ensureCapacity(mSize + 1);
        for (int i = mSize; i > index; i--) mData[i] = mData[i - 1];
        mData[index] = element;
        mSize++;
    }

    @SuppressWarnings("unchecked")
    @Override
    public E remove(int index) {
        checkIndex(index);
        Object old = mData[index];
        for (int i = index; i < mSize - 1; i++) mData[i] = mData[i + 1];
        mData[--mSize] = null;
        return (E) old;
    }

    @Override
    public boolean remove(Object o) {
        int index = indexOf(o);
        if (index < 0) return false;
        remove(index);
        return true;
    }

    protected void removeRange(int fromIndex, int toIndex) {
        if (fromIndex < 0 || toIndex > mSize || fromIndex > toIndex) {
            throw new IndexOutOfBoundsException();
        }
        int count = toIndex - fromIndex;
        if (count == 0) return;
        for (int i = toIndex; i < mSize; i++) {
            mData[i - count] = mData[i];
        }
        for (int i = mSize - count; i < mSize; i++) {
            mData[i] = null;
        }
        mSize -= count;
    }

    @Override
    public void clear() {
        for (int i = 0; i < mSize; i++) mData[i] = null;
        mSize = 0;
    }

    @Override
    public boolean containsAll(Collection<?> c) {
        for (Object o : c) {
            if (!contains(o)) return false;
        }
        return true;
    }

    @Override
    public boolean addAll(Collection<? extends E> c) {
        boolean changed = false;
        for (E e : c) {
            add(e);
            changed = true;
        }
        return changed;
    }

    @Override
    public boolean addAll(int index, Collection<? extends E> c) {
        if (index < 0 || index > mSize) throw new IndexOutOfBoundsException();
        int at = index;
        for (E e : c) {
            add(at++, e);
        }
        return at != index;
    }

    @Override
    public boolean removeAll(Collection<?> c) {
        boolean changed = false;
        for (int i = mSize - 1; i >= 0; i--) {
            if (c.contains(mData[i])) {
                remove(i);
                changed = true;
            }
        }
        return changed;
    }

    @Override
    public boolean retainAll(Collection<?> c) {
        boolean changed = false;
        for (int i = mSize - 1; i >= 0; i--) {
            if (!c.contains(mData[i])) {
                remove(i);
                changed = true;
            }
        }
        return changed;
    }

    @Override
    public Object[] toArray() {
        Object[] out = new Object[mSize];
        for (int i = 0; i < mSize; i++) out[i] = mData[i];
        return out;
    }

    @SuppressWarnings("unchecked")
    @Override
    public <T> T[] toArray(T[] a) {
        if (a.length < mSize) {
            a = (T[]) java.lang.reflect.Array.newInstance(
                    a.getClass().getComponentType(), mSize);
        }
        for (int i = 0; i < mSize; i++) a[i] = (T) mData[i];
        if (a.length > mSize) a[mSize] = null;
        return a;
    }

    @Override
    public Iterator<E> iterator() {
        return new ArrayListIterator();
    }

    private final class ArrayListIterator implements Iterator<E> {
        private int mCursor;

        @Override
        public boolean hasNext() {
            return mCursor < mSize;
        }

        @SuppressWarnings("unchecked")
        @Override
        public E next() {
            if (mCursor >= mSize) throw new IndexOutOfBoundsException();
            return (E) mData[mCursor++];
        }

        @Override
        public void remove() {
            if (mCursor <= 0) throw new IllegalStateException();
            ArrayList.this.remove(--mCursor);
        }
    }
}
