package java.util;

/**
 * Guest 侧 java.util.ArrayDeque（lib owner），双端队列按环形数组实现。
 *
 * <p>按 AOSP 公开面提供常用成员。容量相关构造器只做初始数组预分配；空队列上的
 * remove / get / pop 按 VM 现状返回 null（不抛 NoSuchElementException，该类未供给）。
 */
public class ArrayDeque<E> {

    private Object[] elements;
    private int head;
    private int size;

    public ArrayDeque() {
        elements = new Object[8];
    }

    public ArrayDeque(int numElements) {
        int capacity = numElements <= 0 ? 8 : numElements;
        elements = new Object[capacity];
    }

    public ArrayDeque(Collection<? extends E> source) {
        this(Math.max(8, source.size()));
        for (E item : source) addLast(item);
    }

    public void addFirst(E e) {
        ensureCapacity(size + 1);
        head = (head - 1 + elements.length) % elements.length;
        elements[head] = e;
        size++;
    }

    public void addLast(E e) {
        ensureCapacity(size + 1);
        elements[(head + size) % elements.length] = e;
        size++;
    }

    public boolean offerFirst(E e) {
        addFirst(e);
        return true;
    }

    public boolean offerLast(E e) {
        addLast(e);
        return true;
    }

    public boolean add(E e) {
        addLast(e);
        return true;
    }

    public boolean offer(E e) {
        return offerLast(e);
    }

    @SuppressWarnings("unchecked")
    public E pollFirst() {
        if (size == 0) return null;
        E value = (E) elements[head];
        elements[head] = null;
        head = (head + 1) % elements.length;
        size--;
        return value;
    }

    @SuppressWarnings("unchecked")
    public E pollLast() {
        if (size == 0) return null;
        int index = (head + size - 1) % elements.length;
        E value = (E) elements[index];
        elements[index] = null;
        size--;
        return value;
    }

    public E removeFirst() {
        return pollFirst();
    }

    public E removeLast() {
        return pollLast();
    }

    public E poll() {
        return pollFirst();
    }

    public E remove() {
        return pollFirst();
    }

    @SuppressWarnings("unchecked")
    public E peekFirst() {
        return size == 0 ? null : (E) elements[head];
    }

    @SuppressWarnings("unchecked")
    public E peekLast() {
        return size == 0 ? null : (E) elements[(head + size - 1) % elements.length];
    }

    public E peek() {
        return peekFirst();
    }

    public E getFirst() {
        return peekFirst();
    }

    public E getLast() {
        return peekLast();
    }

    public void push(E e) {
        addFirst(e);
    }

    public E pop() {
        return pollFirst();
    }

    public int size() {
        return size;
    }

    public boolean isEmpty() {
        return size == 0;
    }

    public void clear() {
        for (int i = 0; i < elements.length; i++) elements[i] = null;
        head = 0;
        size = 0;
    }

    public boolean contains(Object value) {
        for (int i = 0; i < size; i++) {
            Object candidate = elements[(head + i) % elements.length];
            if (value == null ? candidate == null : value.equals(candidate)) {
                return true;
            }
        }
        return false;
    }

    public boolean remove(Object value) {
        // 线性重建：保持其余元素相对顺序（AOSP 语义一致）。
        int found = -1;
        for (int i = 0; i < size; i++) {
            Object candidate = elements[(head + i) % elements.length];
            if (value == null ? candidate == null : value.equals(candidate)) {
                found = i;
                break;
            }
        }
        if (found < 0) return false;
        Object[] rebuilt = new Object[elements.length];
        int keep = 0;
        for (int i = 0; i < size; i++) {
            if (i == found) continue;
            rebuilt[keep++] = elements[(head + i) % elements.length];
        }
        elements = rebuilt;
        head = 0;
        size = keep;
        return true;
    }

    public Object[] toArray() {
        Object[] out = new Object[size];
        for (int i = 0; i < size; i++) {
            out[i] = elements[(head + i) % elements.length];
        }
        return out;
    }

    public Iterator<E> iterator() {
        return new DequeIterator();
    }

    private void ensureCapacity(int required) {
        if (required <= elements.length) return;
        int capacity = elements.length * 2;
        if (capacity < required) capacity = required;
        Object[] grown = new Object[capacity];
        for (int i = 0; i < size; i++) {
            grown[i] = elements[(head + i) % elements.length];
        }
        elements = grown;
        head = 0;
    }

    private final class DequeIterator implements Iterator<E> {
        private int cursor;

        @Override
        public boolean hasNext() {
            return cursor < size;
        }

        @SuppressWarnings("unchecked")
        @Override
        public E next() {
            E value = (E) elements[(head + cursor) % elements.length];
            cursor++;
            return value;
        }

        @Override
        public void remove() {
            throw new UnsupportedOperationException("ArrayDeque iterator remove");
        }
    }
}
