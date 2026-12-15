package java.util;

/** Guest-side HashMap（链地址法；零宿主依赖）。 */
public class HashMap<K, V> implements Map<K, V> {
    private static final int DEFAULT_CAPACITY = 16;

    static final class Node<K, V> implements Map.Entry<K, V> {
        final int hash;
        final K key;
        V value;
        Node<K, V> next;

        Node(int hash, K key, V value, Node<K, V> next) {
            this.hash = hash;
            this.key = key;
            this.value = value;
            this.next = next;
        }

        @Override
        public K getKey() {
            return key;
        }

        @Override
        public V getValue() {
            return value;
        }

        @Override
        public V setValue(V newValue) {
            V old = value;
            value = newValue;
            return old;
        }

        @Override
        public boolean equals(Object o) {
            if (!(o instanceof Map.Entry)) return false;
            Map.Entry<?, ?> other = (Map.Entry<?, ?>) o;
            return Objects.equals(key, other.getKey())
                    && Objects.equals(value, other.getValue());
        }

        @Override
        public int hashCode() {
            return Objects.hashCode(key) ^ Objects.hashCode(value);
        }
    }

    private Node<K, V>[] mBuckets;
    private int mSize;

    public HashMap() {
        mBuckets = newNodeArray(DEFAULT_CAPACITY);
    }

    public HashMap(int initialCapacity) {
        if (initialCapacity < 0) throw new IllegalArgumentException("initialCapacity < 0");
        mBuckets = newNodeArray(initialCapacity == 0 ? 1 : initialCapacity);
    }

    public HashMap(int initialCapacity, float loadFactor) {
        this(initialCapacity);
        if (loadFactor <= 0f || Float.isNaN(loadFactor)) {
            throw new IllegalArgumentException("invalid loadFactor");
        }
    }

    public HashMap(Map<? extends K, ? extends V> source) {
        this();
        putAll(source);
    }

    public void putAll(Map<? extends K, ? extends V> source) {
        if (source == null) throw new NullPointerException("source");
        if (source == this) return;
        for (Map.Entry<? extends K, ? extends V> entry : source.entrySet()) {
            put(entry.getKey(), entry.getValue());
        }
    }

    @SuppressWarnings("unchecked")
    private static <K, V> Node<K, V>[] newNodeArray(int capacity) {
        return (Node<K, V>[]) new Node[capacity];
    }

    private static int spread(Object key) {
        int h = key == null ? 0 : key.hashCode();
        return h ^ (h >>> 16);
    }

    private int bucketIndex(int hash) {
        return hash & (mBuckets.length - 1);
    }

    private void resize() {
        if (mSize < (mBuckets.length * 3) / 4) return;
        Node<K, V>[] old = mBuckets;
        mBuckets = newNodeArray(old.length << 1);
        for (int i = 0; i < old.length; i++) {
            Node<K, V> node = old[i];
            while (node != null) {
                Node<K, V> next = node.next;
                int index = bucketIndex(node.hash);
                node.next = mBuckets[index];
                mBuckets[index] = node;
                node = next;
            }
        }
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
    public boolean containsKey(Object key) {
        return findNode(key) != null;
    }

    @Override
    public boolean containsValue(Object value) {
        for (int i = 0; i < mBuckets.length; i++) {
            for (Node<K, V> node = mBuckets[i]; node != null; node = node.next) {
                if (Objects.equals(value, node.value)) return true;
            }
        }
        return false;
    }

    private Node<K, V> findNode(Object key) {
        int hash = spread(key);
        for (Node<K, V> node = mBuckets[bucketIndex(hash)]; node != null; node = node.next) {
            if (node.hash == hash && Objects.equals(key, node.key)) return node;
        }
        return null;
    }

    @Override
    public V get(Object key) {
        Node<K, V> node = findNode(key);
        return node == null ? null : node.value;
    }

    @Override
    public V put(K key, V value) {
        int hash = spread(key);
        int index = bucketIndex(hash);
        for (Node<K, V> node = mBuckets[index]; node != null; node = node.next) {
            if (node.hash == hash && Objects.equals(key, node.key)) {
                V old = node.value;
                node.value = value;
                return old;
            }
        }
        mBuckets[index] = new Node<K, V>(hash, key, value, mBuckets[index]);
        mSize++;
        resize();
        return null;
    }

    @Override
    public V remove(Object key) {
        int hash = spread(key);
        int index = bucketIndex(hash);
        Node<K, V> prev = null;
        for (Node<K, V> node = mBuckets[index]; node != null; node = node.next) {
            if (node.hash == hash && Objects.equals(key, node.key)) {
                if (prev == null) {
                    mBuckets[index] = node.next;
                } else {
                    prev.next = node.next;
                }
                mSize--;
                return node.value;
            }
            prev = node;
        }
        return null;
    }

    @Override
    public void clear() {
        for (int i = 0; i < mBuckets.length; i++) mBuckets[i] = null;
        mSize = 0;
    }

    @Override
    public Set<K> keySet() {
        return new KeyView();
    }

    @Override
    public Collection<V> values() {
        return new ValueView();
    }

    @Override
    public Set<Entry<K, V>> entrySet() {
        return new EntryView();
    }

    private final class KeyView implements Set<K> {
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
            return containsKey(o);
        }

        @Override
        public Iterator<K> iterator() {
            return new Iterator<K>() {
                private int mBucket;
                private Node<K, V> mNext = advance();

                private Node<K, V> advance() {
                    while (mBucket < mBuckets.length) {
                        Node<K, V> node = mBuckets[mBucket++];
                        if (node != null) return node;
                    }
                    return null;
                }

                @Override
                public boolean hasNext() {
                    return mNext != null;
                }

                @Override
                public K next() {
                    if (mNext == null) throw new IndexOutOfBoundsException();
                    K key = mNext.key;
                    mNext = mNext.next != null ? mNext.next : advance();
                    return key;
                }
            };
        }

        @Override
        public boolean add(K e) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean remove(Object o) {
            boolean had = containsKey(o);
            HashMap.this.remove(o);
            return had;
        }

        @Override
        public boolean containsAll(Collection<?> c) {
            for (Object o : c) {
                if (!containsKey(o)) return false;
            }
            return true;
        }

        @Override
        public boolean addAll(Collection<? extends K> c) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean removeAll(Collection<?> c) {
            boolean changed = false;
            for (Object o : c) changed |= remove(o);
            return changed;
        }

        @Override
        public boolean retainAll(Collection<?> c) {
            // AOSP：keySet() 是可移除视图，retainAll 按保留集过滤。
            boolean changed = false;
            Object[] keys = toArray();
            for (int i = 0; i < keys.length; i++) {
                if (!c.contains(keys[i])) {
                    HashMap.this.remove(keys[i]);
                    changed = true;
                }
            }
            return changed;
        }

        @Override
        public void clear() {
            HashMap.this.clear();
        }

        @Override
        public Object[] toArray() {
            Object[] out = new Object[mSize];
            int at = 0;
            for (Node<K, V> node : allNodes()) out[at++] = node.key;
            return out;
        }

        @SuppressWarnings("unchecked")
        @Override
        public <T> T[] toArray(T[] a) {
            if (a.length < mSize) {
                a = (T[]) java.lang.reflect.Array.newInstance(
                        a.getClass().getComponentType(), mSize);
            }
            int at = 0;
            for (Node<K, V> node : allNodes()) a[at++] = (T) node.key;
            if (a.length > mSize) a[mSize] = null;
            return a;
        }
    }

    private final class ValueView implements Collection<V> {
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
            return containsValue(o);
        }

        @Override
        public Iterator<V> iterator() {
            final Iterator<Entry<K, V>> entries = entrySet().iterator();
            return new Iterator<V>() {
                @Override
                public boolean hasNext() {
                    return entries.hasNext();
                }

                @Override
                public V next() {
                    return entries.next().getValue();
                }
            };
        }

        @Override
        public boolean add(V e) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean remove(Object o) {
            // AOSP：values() 是 map 的可见视图，支持按值移除（首个匹配）。
            Object[] nodes = allNodes();
            for (int i = 0; i < nodes.length; i++) {
                @SuppressWarnings("unchecked")
                Node<K, V> node = (Node<K, V>) nodes[i];
                if (node == null) continue;
                if (Objects.equals(o, node.value)) {
                    HashMap.this.remove(node.key);
                    return true;
                }
            }
            return false;
        }

        @Override
        public boolean containsAll(Collection<?> c) {
            for (Object o : c) {
                if (!containsValue(o)) return false;
            }
            return true;
        }

        @Override
        public boolean addAll(Collection<? extends V> c) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean removeAll(Collection<?> c) {
            boolean changed = false;
            Object[] nodes = allNodes();
            for (int i = 0; i < nodes.length; i++) {
                @SuppressWarnings("unchecked")
                Node<K, V> node = (Node<K, V>) nodes[i];
                if (node == null) continue;
                if (c.contains(node.value)) {
                    HashMap.this.remove(node.key);
                    changed = true;
                }
            }
            return changed;
        }

        @Override
        public boolean retainAll(Collection<?> c) {
            boolean changed = false;
            Object[] nodes = allNodes();
            for (int i = 0; i < nodes.length; i++) {
                @SuppressWarnings("unchecked")
                Node<K, V> node = (Node<K, V>) nodes[i];
                if (node == null) continue;
                if (!c.contains(node.value)) {
                    HashMap.this.remove(node.key);
                    changed = true;
                }
            }
            return changed;
        }

        @Override
        public void clear() {
            HashMap.this.clear();
        }

        @Override
        public Object[] toArray() {
            Object[] out = new Object[mSize];
            int at = 0;
            for (Node<K, V> node : allNodes()) out[at++] = node.value;
            return out;
        }

        @SuppressWarnings("unchecked")
        @Override
        public <T> T[] toArray(T[] a) {
            if (a.length < mSize) {
                a = (T[]) java.lang.reflect.Array.newInstance(
                        a.getClass().getComponentType(), mSize);
            }
            int at = 0;
            for (Node<K, V> node : allNodes()) a[at++] = (T) node.value;
            if (a.length > mSize) a[mSize] = null;
            return a;
        }
    }

    private final class EntryView implements Set<Entry<K, V>> {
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
            if (!(o instanceof Map.Entry)) return false;
            Map.Entry<?, ?> other = (Map.Entry<?, ?>) o;
            Node<K, V> node = findNode(other.getKey());
            return node != null && Objects.equals(node.value, other.getValue());
        }

        @Override
        public Iterator<Entry<K, V>> iterator() {
            return new Iterator<Entry<K, V>>() {
                private int mBucket;
                private Node<K, V> mNext = advance();

                private Node<K, V> advance() {
                    while (mBucket < mBuckets.length) {
                        Node<K, V> node = mBuckets[mBucket++];
                        if (node != null) return node;
                    }
                    return null;
                }

                @Override
                public boolean hasNext() {
                    return mNext != null;
                }

                @Override
                public Entry<K, V> next() {
                    if (mNext == null) throw new IndexOutOfBoundsException();
                    Node<K, V> node = mNext;
                    mNext = mNext.next != null ? mNext.next : advance();
                    return node;
                }
            };
        }

        @Override
        public boolean add(Entry<K, V> e) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean remove(Object o) {
            if (!(o instanceof Map.Entry)) return false;
            Map.Entry<?, ?> other = (Map.Entry<?, ?>) o;
            boolean had = containsKey(other.getKey());
            HashMap.this.remove(other.getKey());
            return had;
        }

        @Override
        public boolean containsAll(Collection<?> c) {
            for (Object o : c) {
                if (!contains(o)) return false;
            }
            return true;
        }

        @Override
        public boolean addAll(Collection<? extends Entry<K, V>> c) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean removeAll(Collection<?> c) {
            boolean changed = false;
            for (Object o : c) changed |= remove(o);
            return changed;
        }

        @Override
        public boolean retainAll(Collection<?> c) {
            // AOSP：entrySet() 是可移除视图，retainAll 按保留集过滤。
            boolean changed = false;
            Object[] entries = toArray();
            for (int i = 0; i < entries.length; i++) {
                if (!c.contains(entries[i])) {
                    @SuppressWarnings("unchecked")
                    Map.Entry<K, V> entry = (Map.Entry<K, V>) entries[i];
                    HashMap.this.remove(entry.getKey());
                    changed = true;
                }
            }
            return changed;
        }

        @Override
        public void clear() {
            HashMap.this.clear();
        }

        @Override
        public Object[] toArray() {
            Object[] out = new Object[mSize];
            int at = 0;
            for (Node<K, V> node : allNodes()) out[at++] = node;
            return out;
        }

        @SuppressWarnings("unchecked")
        @Override
        public <T> T[] toArray(T[] a) {
            if (a.length < mSize) {
                a = (T[]) java.lang.reflect.Array.newInstance(
                        a.getClass().getComponentType(), mSize);
            }
            int at = 0;
            for (Node<K, V> node : allNodes()) a[at++] = (T) node;
            if (a.length > mSize) a[mSize] = null;
            return a;
        }
    }

    private Node<K, V>[] allNodes() {
        // 注意：空 map 必须返回 0 长数组。曾经用 "mSize==0 ? 1 : mSize" 留了一个
        // null 槽，视图的 removeAll/retainAll 遍历时踩空（iget on null Node）。
        Node<K, V>[] all = newNodeArray(mSize);
        int at = 0;
        for (int i = 0; i < mBuckets.length; i++) {
            for (Node<K, V> node = mBuckets[i]; node != null && at < all.length; node = node.next) {
                all[at++] = node;
            }
        }
        return all;
    }
}
