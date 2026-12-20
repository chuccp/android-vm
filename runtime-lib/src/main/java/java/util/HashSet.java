package java.util;

import java.io.Serializable;

public class HashSet<E> implements Set<E>, Cloneable, Serializable {
    private static final Object PRESENT = new Object();
    private final HashMap<E, Object> map;

    public HashSet() {
        map = new HashMap<E, Object>();
    }

    public HashSet(int capacity) {
        map = new HashMap<E, Object>(capacity);
    }

    public HashSet(int capacity, float loadFactor) {
        map = new HashMap<E, Object>(capacity, loadFactor);
    }

    public HashSet(Collection<? extends E> source) {
        map = new HashMap<E, Object>(Math.max(16, source.size() * 2));
        for (E value : source) map.put(value, PRESENT);
    }

    HashSet(int initialCapacity, float loadFactor, boolean dummy) {
        this(initialCapacity, loadFactor);
    }

    @Override
    public int size() {
        return map.size();
    }

    @Override
    public boolean isEmpty() {
        return map.isEmpty();
    }

    @Override
    public boolean contains(Object value) {
        return map.containsKey(value);
    }

    @Override
    public Iterator<E> iterator() {
        return map.keySet().iterator();
    }

    @Override
    public Spliterator<E> spliterator() {
        return new Spliterator<E>() {
            private final Iterator<E> iterator = map.keySet().iterator();
            private long remaining = map.size();

            @Override
            public boolean tryAdvance(java.util.function.Consumer<? super E> action) {
                if (!iterator.hasNext()) return false;
                action.accept(iterator.next());
                remaining--;
                return true;
            }

            @Override
            public Spliterator<E> trySplit() {
                return null;
            }

            @Override
            public long estimateSize() {
                return remaining;
            }

            @Override
            public int characteristics() {
                return DISTINCT | SIZED;
            }
        };
    }

    @Override
    public Object[] toArray() {
        Object[] result = new Object[map.size()];
        int index = 0;
        for (E value : map.keySet()) result[index++] = value;
        return result;
    }

    @Override
    @SuppressWarnings("unchecked")
    public <T> T[] toArray(T[] target) {
        int size = map.size();
        // Java 语义：目标数组容量不足时必须分配与 target 相同元素类型的数组
        // （不能固定 Object[]，否则调用方 (String[]) toArray(new String[0])
        // 会在 check-cast 抛 ClassCastException）。
        @SuppressWarnings("unchecked")
        T[] result = target.length >= size ? target :
                (T[]) java.lang.reflect.Array.newInstance(
                        target.getClass().getComponentType(), size);
        int index = 0;
        for (E value : map.keySet()) result[index++] = (T) value;
        if (result.length > size) result[size] = null;
        return result;
    }

    @Override
    public boolean add(E value) {
        return map.put(value, PRESENT) == null;
    }

    @Override
    public boolean remove(Object value) {
        return map.remove(value) != null;
    }

    @Override
    public boolean containsAll(Collection<?> values) {
        for (Object value : values) {
            if (!contains(value)) return false;
        }
        return true;
    }

    @Override
    public boolean addAll(Collection<? extends E> values) {
        boolean changed = false;
        for (E value : values) changed |= add(value);
        return changed;
    }

    @Override
    public boolean removeAll(Collection<?> values) {
        boolean changed = false;
        for (Object value : values) changed |= remove(value);
        return changed;
    }

    @Override
    public boolean retainAll(Collection<?> values) {
        boolean changed = false;
        Iterator<E> iterator = iterator();
        while (iterator.hasNext()) {
            if (!values.contains(iterator.next())) {
                iterator.remove();
                changed = true;
            }
        }
        return changed;
    }

    @Override
    public void clear() {
        map.clear();
    }
}
