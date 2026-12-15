package java.util;

/**
 * Guest-side java.util.Collections（lib 实现，零宿主依赖）。
 *
 * <p>为什么必须在 lib：lib 版集合（ArrayList/HashMap/HashSet）是 guest 对象、没有
 * 宿主句柄。一旦把它们作为参数交给宿主桥（例如宿主版 Collections.synchronizedMap），
 * 参数编码只能降级成 null，宿主编排即 NPE。集合工具与集合本体必须同侧。
 */
public final class Collections {
    @SuppressWarnings("rawtypes")
    public static final List EMPTY_LIST = new ArrayList();
    @SuppressWarnings("rawtypes")
    public static final Set EMPTY_SET = new HashSet();
    @SuppressWarnings("rawtypes")
    public static final Map EMPTY_MAP = new HashMap();

    private Collections() {
    }

    public static <T> List<T> emptyList() {
        return new ArrayList<T>();
    }

    public static <T> Set<T> emptySet() {
        return new HashSet<T>();
    }

    public static <K, V> Map<K, V> emptyMap() {
        return new HashMap<K, V>();
    }

    public static <T> List<T> singletonList(T o) {
        List<T> list = new ArrayList<T>(1);
        list.add(o);
        return list;
    }

    public static <T> Set<T> singleton(T o) {
        Set<T> set = new HashSet<T>();
        set.add(o);
        return set;
    }

    public static <K, V> Map<K, V> singletonMap(K key, V value) {
        Map<K, V> map = new HashMap<K, V>();
        map.put(key, value);
        return map;
    }

    @SafeVarargs
    public static <T> boolean addAll(Collection<? super T> c, T... elements) {
        boolean changed = false;
        for (int i = 0; i < elements.length; i++) changed |= c.add(elements[i]);
        return changed;
    }

    public static void reverse(List<?> list) {
        int size = list.size();
        for (int i = 0, j = size - 1; i < j; i++, j--) {
            swap(list, i, j);
        }
    }

    @SuppressWarnings("unchecked")
    private static <T> void swap(List<T> list, int i, int j) {
        T a = list.get(i);
        list.set(i, list.get(j));
        list.set(j, a);
    }

    @SuppressWarnings("unchecked")
    public static <T extends Comparable<? super T>> void sort(List<T> list) {
        Comparator<T> natural = new Comparator<T>() {
            @Override
            public int compare(T o1, T o2) {
                return o1 == null ? (o2 == null ? 0 : -1) : o1.compareTo(o2);
            }
        };
        sort(list, natural);
    }

    /** 归并排序（稳定，O(n log n)）；不改动了 Iterator 的语义，仅重排元素槽。 */
    public static <T> void sort(List<T> list, Comparator<? super T> c) {
        if (list == null || list.size() < 2) return;
        Object[] data = list.toArray();
        mergeSort(data, 0, data.length, c);
        for (int i = 0; i < data.length; i++) {
            @SuppressWarnings("unchecked")
            T value = (T) data[i];
            list.set(i, value);
        }
    }

    @SuppressWarnings("unchecked")
    private static <T> void mergeSort(Object[] data, int from, int to, Comparator<? super T> c) {
        if (to - from < 2) return;
        int mid = (from + to) >>> 1;
        mergeSort(data, from, mid, c);
        mergeSort(data, mid, to, c);
        Object[] merged = new Object[to - from];
        int l = from;
        int r = mid;
        int at = 0;
        while (l < mid && r < to) {
            if (c.compare((T) data[r], (T) data[l]) < 0) {
                merged[at++] = data[r++];
            } else {
                merged[at++] = data[l++];
            }
        }
        while (l < mid) merged[at++] = data[l++];
        while (r < to) merged[at++] = data[r++];
        for (int i = 0; i < merged.length; i++) data[from + i] = merged[i];
    }

    public static <T> Collection<T> unmodifiableCollection(Collection<T> c) {
        return new UnmodifiableCollection<T>(c);
    }

    public static <T> List<T> unmodifiableList(List<T> list) {
        return new UnmodifiableList<T>(list);
    }

    public static <T> Set<T> unmodifiableSet(Set<T> s) {
        return new UnmodifiableSet<T>(s);
    }

    public static <K, V> Map<K, V> unmodifiableMap(Map<K, V> m) {
        return new UnmodifiableMap<K, V>(m);
    }

    public static <T> Collection<T> synchronizedCollection(Collection<T> c) {
        return new SynchronizedCollection<T>(c);
    }

    public static <K, V> Map<K, V> synchronizedMap(Map<K, V> m) {
        return new SynchronizedMap<K, V>(m);
    }

    public static <T> List<T> synchronizedList(List<T> list) {
        return new SynchronizedList<T>(list);
    }

    public static <T> Set<T> synchronizedSet(Set<T> s) {
        return new SynchronizedSet<T>(s);
    }

    private static final class UnmodifiableCollection<T> implements Collection<T> {
        private final Collection<T> c;

        UnmodifiableCollection(Collection<T> delegate) {
            c = delegate;
        }

        @Override
        public int size() {
            return c.size();
        }

        @Override
        public boolean isEmpty() {
            return c.isEmpty();
        }

        @Override
        public boolean contains(Object o) {
            return c.contains(o);
        }

        @Override
        public Iterator<T> iterator() {
            return c.iterator();
        }

        @Override
        public Object[] toArray() {
            return c.toArray();
        }

        @Override
        public <S> S[] toArray(S[] a) {
            return c.toArray(a);
        }

        @Override
        public boolean add(T e) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean remove(Object o) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean containsAll(Collection<?> other) {
            return c.containsAll(other);
        }

        @Override
        public boolean addAll(Collection<? extends T> other) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean removeAll(Collection<?> other) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean retainAll(Collection<?> other) {
            throw new UnsupportedOperationException();
        }

        @Override
        public void clear() {
            throw new UnsupportedOperationException();
        }
    }

    private static final class UnmodifiableList<T> implements List<T> {
        private final List<T> l;

        UnmodifiableList(List<T> delegate) {
            l = delegate;
        }

        @Override
        public int size() {
            return l.size();
        }

        @Override
        public boolean isEmpty() {
            return l.isEmpty();
        }

        @Override
        public boolean contains(Object o) {
            return l.contains(o);
        }

        @Override
        public Iterator<T> iterator() {
            return l.iterator();
        }

        @Override
        public Object[] toArray() {
            return l.toArray();
        }

        @Override
        public <S> S[] toArray(S[] a) {
            return l.toArray(a);
        }

        @Override
        public boolean add(T e) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean remove(Object o) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean containsAll(Collection<?> other) {
            return l.containsAll(other);
        }

        @Override
        public boolean addAll(Collection<? extends T> other) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean removeAll(Collection<?> other) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean retainAll(Collection<?> other) {
            throw new UnsupportedOperationException();
        }

        @Override
        public void clear() {
            throw new UnsupportedOperationException();
        }

        @Override
        public T get(int index) {
            return l.get(index);
        }

        @Override
        public T set(int index, T element) {
            throw new UnsupportedOperationException();
        }

        @Override
        public void add(int index, T element) {
            throw new UnsupportedOperationException();
        }

        @Override
        public T remove(int index) {
            throw new UnsupportedOperationException();
        }

        @Override
        public int indexOf(Object o) {
            return l.indexOf(o);
        }

        @Override
        public int lastIndexOf(Object o) {
            return l.lastIndexOf(o);
        }

        @Override
        public boolean addAll(int index, Collection<? extends T> other) {
            throw new UnsupportedOperationException();
        }
    }

    private static final class UnmodifiableSet<T> implements Set<T> {
        private final Set<T> s;

        UnmodifiableSet(Set<T> delegate) {
            s = delegate;
        }

        @Override
        public int size() {
            return s.size();
        }

        @Override
        public boolean isEmpty() {
            return s.isEmpty();
        }

        @Override
        public boolean contains(Object o) {
            return s.contains(o);
        }

        @Override
        public Iterator<T> iterator() {
            return s.iterator();
        }

        @Override
        public Object[] toArray() {
            return s.toArray();
        }

        @Override
        public <S> S[] toArray(S[] a) {
            return s.toArray(a);
        }

        @Override
        public boolean add(T e) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean remove(Object o) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean containsAll(Collection<?> other) {
            return s.containsAll(other);
        }

        @Override
        public boolean addAll(Collection<? extends T> other) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean removeAll(Collection<?> other) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean retainAll(Collection<?> other) {
            throw new UnsupportedOperationException();
        }

        @Override
        public void clear() {
            throw new UnsupportedOperationException();
        }
    }

    private static final class UnmodifiableMap<K, V> implements Map<K, V> {
        private final Map<K, V> m;

        UnmodifiableMap(Map<K, V> delegate) {
            m = delegate;
        }

        @Override
        public int size() {
            return m.size();
        }

        @Override
        public boolean isEmpty() {
            return m.isEmpty();
        }

        @Override
        public boolean containsKey(Object key) {
            return m.containsKey(key);
        }

        @Override
        public boolean containsValue(Object value) {
            return m.containsValue(value);
        }

        @Override
        public V get(Object key) {
            return m.get(key);
        }

        @Override
        public V put(K key, V value) {
            throw new UnsupportedOperationException();
        }

        @Override
        public V remove(Object key) {
            throw new UnsupportedOperationException();
        }

        @Override
        public void clear() {
            throw new UnsupportedOperationException();
        }

        @Override
        public Set<K> keySet() {
            return m.keySet();
        }

        @Override
        public Collection<V> values() {
            return m.values();
        }

        @Override
        public Set<Entry<K, V>> entrySet() {
            return m.entrySet();
        }
    }

    private static final class SynchronizedCollection<T> implements Collection<T> {
        private final Collection<T> c;
        private final Object mutex = new Object();

        SynchronizedCollection(Collection<T> delegate) {
            c = delegate;
        }

        @Override
        public int size() {
            synchronized (mutex) {
                return c.size();
            }
        }

        @Override
        public boolean isEmpty() {
            synchronized (mutex) {
                return c.isEmpty();
            }
        }

        @Override
        public boolean contains(Object o) {
            synchronized (mutex) {
                return c.contains(o);
            }
        }

        @Override
        public Iterator<T> iterator() {
            return c.iterator();
        }

        @Override
        public Object[] toArray() {
            synchronized (mutex) {
                return c.toArray();
            }
        }

        @Override
        public <S> S[] toArray(S[] a) {
            synchronized (mutex) {
                return c.toArray(a);
            }
        }

        @Override
        public boolean add(T e) {
            synchronized (mutex) {
                return c.add(e);
            }
        }

        @Override
        public boolean remove(Object o) {
            synchronized (mutex) {
                return c.remove(o);
            }
        }

        @Override
        public boolean containsAll(Collection<?> other) {
            synchronized (mutex) {
                return c.containsAll(other);
            }
        }

        @Override
        public boolean addAll(Collection<? extends T> other) {
            synchronized (mutex) {
                return c.addAll(other);
            }
        }

        @Override
        public boolean removeAll(Collection<?> other) {
            synchronized (mutex) {
                return c.removeAll(other);
            }
        }

        @Override
        public boolean retainAll(Collection<?> other) {
            synchronized (mutex) {
                return c.retainAll(other);
            }
        }

        @Override
        public void clear() {
            synchronized (mutex) {
                c.clear();
            }
        }
    }

    private static final class SynchronizedMap<K, V> implements Map<K, V> {
        private final Map<K, V> m;
        private final Object mutex = new Object();

        SynchronizedMap(Map<K, V> delegate) {
            m = delegate;
        }

        @Override
        public int size() {
            synchronized (mutex) {
                return m.size();
            }
        }

        @Override
        public boolean isEmpty() {
            synchronized (mutex) {
                return m.isEmpty();
            }
        }

        @Override
        public boolean containsKey(Object key) {
            synchronized (mutex) {
                return m.containsKey(key);
            }
        }

        @Override
        public boolean containsValue(Object value) {
            synchronized (mutex) {
                return m.containsValue(value);
            }
        }

        @Override
        public V get(Object key) {
            synchronized (mutex) {
                return m.get(key);
            }
        }

        @Override
        public V put(K key, V value) {
            synchronized (mutex) {
                return m.put(key, value);
            }
        }

        @Override
        public V remove(Object key) {
            synchronized (mutex) {
                return m.remove(key);
            }
        }

        @Override
        public void clear() {
            synchronized (mutex) {
                m.clear();
            }
        }

        @Override
        public Set<K> keySet() {
            return m.keySet();
        }

        @Override
        public Collection<V> values() {
            return m.values();
        }

        @Override
        public Set<Entry<K, V>> entrySet() {
            return m.entrySet();
        }
    }

    private static final class SynchronizedList<T> implements List<T> {
        private final List<T> l;
        private final Object mutex = new Object();

        SynchronizedList(List<T> delegate) {
            l = delegate;
        }

        @Override
        public int size() {
            synchronized (mutex) {
                return l.size();
            }
        }

        @Override
        public boolean isEmpty() {
            synchronized (mutex) {
                return l.isEmpty();
            }
        }

        @Override
        public boolean contains(Object o) {
            synchronized (mutex) {
                return l.contains(o);
            }
        }

        @Override
        public Iterator<T> iterator() {
            return l.iterator();
        }

        @Override
        public Object[] toArray() {
            synchronized (mutex) {
                return l.toArray();
            }
        }

        @Override
        public <S> S[] toArray(S[] a) {
            synchronized (mutex) {
                return l.toArray(a);
            }
        }

        @Override
        public boolean add(T e) {
            synchronized (mutex) {
                return l.add(e);
            }
        }

        @Override
        public boolean remove(Object o) {
            synchronized (mutex) {
                return l.remove(o);
            }
        }

        @Override
        public boolean containsAll(Collection<?> c) {
            synchronized (mutex) {
                return l.containsAll(c);
            }
        }

        @Override
        public boolean addAll(Collection<? extends T> c) {
            synchronized (mutex) {
                return l.addAll(c);
            }
        }

        @Override
        public boolean removeAll(Collection<?> c) {
            synchronized (mutex) {
                return l.removeAll(c);
            }
        }

        @Override
        public boolean retainAll(Collection<?> c) {
            synchronized (mutex) {
                return l.retainAll(c);
            }
        }

        @Override
        public void clear() {
            synchronized (mutex) {
                l.clear();
            }
        }

        @Override
        public T get(int index) {
            synchronized (mutex) {
                return l.get(index);
            }
        }

        @Override
        public T set(int index, T element) {
            synchronized (mutex) {
                return l.set(index, element);
            }
        }

        @Override
        public void add(int index, T element) {
            synchronized (mutex) {
                l.add(index, element);
            }
        }

        @Override
        public T remove(int index) {
            synchronized (mutex) {
                return l.remove(index);
            }
        }

        @Override
        public int indexOf(Object o) {
            synchronized (mutex) {
                return l.indexOf(o);
            }
        }

        @Override
        public int lastIndexOf(Object o) {
            synchronized (mutex) {
                return l.lastIndexOf(o);
            }
        }

        @Override
        public boolean addAll(int index, Collection<? extends T> c) {
            synchronized (mutex) {
                return l.addAll(index, c);
            }
        }
    }

    private static final class SynchronizedSet<T> implements Set<T> {
        private final Set<T> s;
        private final Object mutex = new Object();

        SynchronizedSet(Set<T> delegate) {
            s = delegate;
        }

        @Override
        public int size() {
            synchronized (mutex) {
                return s.size();
            }
        }

        @Override
        public boolean isEmpty() {
            synchronized (mutex) {
                return s.isEmpty();
            }
        }

        @Override
        public boolean contains(Object o) {
            synchronized (mutex) {
                return s.contains(o);
            }
        }

        @Override
        public Iterator<T> iterator() {
            return s.iterator();
        }

        @Override
        public Object[] toArray() {
            synchronized (mutex) {
                return s.toArray();
            }
        }

        @Override
        public <S> S[] toArray(S[] a) {
            synchronized (mutex) {
                return s.toArray(a);
            }
        }

        @Override
        public boolean add(T e) {
            synchronized (mutex) {
                return s.add(e);
            }
        }

        @Override
        public boolean remove(Object o) {
            synchronized (mutex) {
                return s.remove(o);
            }
        }

        @Override
        public boolean containsAll(Collection<?> c) {
            synchronized (mutex) {
                return s.containsAll(c);
            }
        }

        @Override
        public boolean addAll(Collection<? extends T> c) {
            synchronized (mutex) {
                return s.addAll(c);
            }
        }

        @Override
        public boolean removeAll(Collection<?> c) {
            synchronized (mutex) {
                return s.removeAll(c);
            }
        }

        @Override
        public boolean retainAll(Collection<?> c) {
            synchronized (mutex) {
                return s.retainAll(c);
            }
        }

        @Override
        public void clear() {
            synchronized (mutex) {
                s.clear();
            }
        }
    }

    /**
     * AOSP/JDK 同形：按给定 Map 的键集派生一个 Set 视图。
     *
     * <p>键集语义：add 写入 map (key -> TRUE)，contains/remove 走 map。
     * 直跑线的兼容夹具会用它构造弱一致集合，缺失会以 NoSuchMethodError 中断。
     */
    public static <E> Set<E> newSetFromMap(Map<E, Boolean> map) {
        return new SetFromMap<>(map);
    }

    private static final class SetFromMap<E> implements Set<E> {
        private final Map<E, Boolean> mMap;

        SetFromMap(Map<E, Boolean> map) {
            mMap = map;
        }

        @Override
        public int size() {
            return mMap.size();
        }

        @Override
        public boolean isEmpty() {
            return mMap.isEmpty();
        }

        @Override
        public boolean contains(Object o) {
            return mMap.containsKey(o);
        }

        @Override
        public Object[] toArray() {
            return mMap.keySet().toArray();
        }

        @Override
        @SuppressWarnings("unchecked")
        public <T> T[] toArray(T[] a) {
            Object[] keys = toArray();
            if (a == null || a.length < keys.length) {
                return (T[]) keys;
            }
            for (int i = 0; i < keys.length; i++) a[i] = (T) keys[i];
            return a;
        }

        @Override
        public boolean add(E e) {
            return mMap.put(e, Boolean.TRUE) == null;
        }

        @Override
        public boolean remove(Object o) {
            return mMap.remove(o) != null;
        }

        @Override
        public boolean containsAll(Collection<?> c) {
            if (c == null) return true;
            Iterator<?> it = c.iterator();
            while (it.hasNext()) {
                if (!contains(it.next())) return false;
            }
            return true;
        }

        @Override
        public boolean addAll(Collection<? extends E> c) {
            if (c == null) return false;
            boolean changed = false;
            Iterator<? extends E> it = c.iterator();
            while (it.hasNext()) {
                if (add(it.next())) changed = true;
            }
            return changed;
        }

        @Override
        public boolean removeAll(Collection<?> c) {
            if (c == null) return false;
            boolean changed = false;
            Object[] keys = toArray();
            for (Object key : keys) {
                if (c.contains((E) key) != (keys == null)) { }
            }
            Iterator<?> it = c.iterator();
            while (it.hasNext()) {
                if (remove(it.next())) changed = true;
            }
            return changed;
        }

        @Override
        public boolean retainAll(Collection<?> c) {
            if (c == null) return false;
            boolean changed = false;
            Object[] keys = toArray();
            for (Object key : keys) {
                if (c.contains(key)) continue;
                if (remove(key)) changed = true;
            }
            return changed;
        }

        @Override
        public void clear() {
            mMap.clear();
        }

        @Override
        @SuppressWarnings("unchecked")
        public Iterator<E> iterator() {
            return (Iterator<E>) mMap.keySet().iterator();
        }
    }
}
