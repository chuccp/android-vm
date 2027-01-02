package java.util;

import java.io.IOException;
import java.io.InvalidObjectException;
import java.io.ObjectInputStream;
import java.io.ObjectOutputStream;
import java.io.Serializable;

public class HashMap<K, V> implements Map<K, V>, Cloneable, Serializable {
    private static final int DEFAULT_CAPACITY = 16;
    private static final float DEFAULT_LOAD_FACTOR = 0.75f;

    private static final class Node<K, V> {
        final int hash;
        final K key;
        V value;
        Node<K, V> next;
        Node<K, V> before;
        Node<K, V> after;

        Node(int hash, K key, V value) {
            this.hash = hash;
            this.key = key;
            this.value = value;
        }
    }

    private transient Node<K, V>[] table;
    private transient Node<K, V> head;
    private transient Node<K, V> tail;
    private transient int size;
    private transient int threshold;
    private float loadFactor;

    public HashMap() {
        this(DEFAULT_CAPACITY, DEFAULT_LOAD_FACTOR);
    }

    public HashMap(int capacity) {
        this(capacity, DEFAULT_LOAD_FACTOR);
    }

    public HashMap(int capacity, float loadFactor) {
        if (capacity < 0) throw new IllegalArgumentException();
        if (loadFactor <= 0 || Float.isNaN(loadFactor)) {
            throw new IllegalArgumentException();
        }
        this.loadFactor = loadFactor;
        // Lazy table allocation (AOSP/OpenJDK semantics): most JSON/fastjson
        // maps are tiny, eagerly allocating Node[16] dominated parse cost.
        // threshold holds the initial table length until the first put.
        table = null;
        threshold = tableSizeFor(capacity < 1 ? 1 : capacity);
    }

    public HashMap(Map<? extends K, ? extends V> source) {
        this(Math.max(16, source.size() * 2), DEFAULT_LOAD_FACTOR);
        putAll(source);
    }

    @SuppressWarnings("unchecked")
    private static <K, V> Node<K, V>[] newNodeArray(int length) {
        return (Node<K, V>[]) new Node[length];
    }

    protected static boolean equal(Object left, Object right) {
        return left == right || (left != null && left.equals(right));
    }

    private static int spread(int hash) {
        return hash ^ (hash >>> 16);
    }

    private static int hashOf(Object key) {
        return key == null ? 0 : spread(key.hashCode());
    }

    private Node<K, V> findNode(Object key) {
        Node<K, V>[] tab = table;
        if (tab == null) return null;
        int hash = hashOf(key);
        Node<K, V> node = tab[hash & (tab.length - 1)];
        while (node != null) {
            if (node.hash == hash && equal(node.key, key)) return node;
            node = node.next;
        }
        return null;
    }

    /** LinkedHashMap 覆写为 true 以保持插入序；普通 HashMap 按 AOSP 桶序遍历。 */
    protected boolean isLinkedIteration() {
        return false;
    }

    protected final int find(Object key) {
        Node<K, V> node = findNode(key);
        if (node == null) return -1;
        int index = 0;
        for (Node<K, V> cursor = head; cursor != null; cursor = cursor.after) {
            if (cursor == node) return index;
            index++;
        }
        return -1;
    }

    @SuppressWarnings("unchecked")
    private void rehash() {
        Node<K, V>[] oldTable = table;
        if (oldTable == null) {
            int length = tableSizeFor(threshold > 0 ? threshold : DEFAULT_CAPACITY);
            table = newNodeArray(length);
            threshold = (int) (length * loadFactor);
            if (threshold < 1) threshold = 1;
            return;
        }
        int oldCap = oldTable.length;
        Node<K, V>[] newTable = newNodeArray(oldCap * 2);
        for (int j = 0; j < oldCap; j++) {
            Node<K, V> e = oldTable[j];
            if (e == null) continue;
            Node<K, V> loHead = null, loTail = null;
            Node<K, V> hiHead = null, hiTail = null;
            while (e != null) {
                Node<K, V> next = e.next;
                if ((e.hash & oldCap) == 0) {
                    if (loTail == null) loHead = e;
                    else loTail.next = e;
                    loTail = e;
                } else {
                    if (hiTail == null) hiHead = e;
                    else hiTail.next = e;
                    hiTail = e;
                }
                e = next;
            }
            if (loTail != null) {
                loTail.next = null;
                newTable[j] = loHead;
            }
            if (hiTail != null) {
                hiTail.next = null;
                newTable[j + oldCap] = hiHead;
            }
        }
        table = newTable;
        threshold = (int) (newTable.length * loadFactor);
        if (threshold < 1) threshold = 1;
    }

    private void appendOrder(Node<K, V> node) {
        if (tail == null) {
            head = node;
            tail = node;
        } else {
            tail.after = node;
            node.before = tail;
            tail = node;
        }
    }

    private void unlinkOrder(Node<K, V> node) {
        Node<K, V> before = node.before;
        Node<K, V> after = node.after;
        if (before == null) head = after; else before.after = after;
        if (after == null) tail = before; else after.before = before;
        node.before = null;
        node.after = null;
    }

    private void unlinkBucket(Node<K, V> target) {
        Node<K, V>[] tab = table;
        int index = target.hash & (tab.length - 1);
        Node<K, V> node = tab[index];
        Node<K, V> previous = null;
        while (node != null) {
            if (node == target) {
                if (previous == null) tab[index] = node.next;
                else previous.next = node.next;
                target.next = null;
                return;
            }
            previous = node;
            node = node.next;
        }
    }

    private Node<K, V> addNode(K key, V value, int hash) {
        if (size + 1 > threshold) rehash();
        Node<K, V> node = new Node<K, V>(hash, key, value);
        int index = hash & (table.length - 1);
        Node<K, V> bucket = table[index];
        if (bucket == null) {
            table[index] = node;
        } else {
            while (bucket.next != null) bucket = bucket.next;
            bucket.next = node;
        }
        appendOrder(node);
        size++;
        return node;
    }

    private Node<K, V> removeNode(Object key) {
        Node<K, V> node = findNode(key);
        if (node == null) return null;
        unlinkBucket(node);
        unlinkOrder(node);
        size--;
        return node;
    }

    @Override
    public int size() {
        return size;
    }

    @Override
    public boolean isEmpty() {
        return size == 0;
    }

    @Override
    public boolean containsKey(Object key) {
        return findNode(key) != null;
    }

    @Override
    public boolean containsValue(Object value) {
        for (Node<K, V> node = head; node != null; node = node.after) {
            if (equal(node.value, value)) return true;
        }
        return false;
    }

    @Override
    public V get(Object key) {
        Node<K, V> node = findNode(key);
        return node == null ? null : node.value;
    }

    public V getOrDefault(Object key, V defaultValue) {
        Node<K, V> node = findNode(key);
        return node == null ? defaultValue : node.value;
    }

    @Override
    public V put(K key, V value) {
        int hash = hashOf(key);
        Node<K, V>[] tab = table;
        Node<K, V> node = tab[hash & (tab.length - 1)];
        while (node != null) {
            if (node.hash == hash && equal(node.key, key)) {
                V previous = node.value;
                node.value = value;
                return previous;
            }
            node = node.next;
        }
        addNode(key, value, hash);
        return null;
    }

    public V putIfAbsent(K key, V value) {
        V existing = get(key);
        if (existing == null) {
            put(key, value);
            return null;
        }
        return existing;
    }

    @Override
    public V remove(Object key) {
        Node<K, V> node = removeNode(key);
        return node == null ? null : node.value;
    }

    public boolean remove(Object key, Object value) {
        Node<K, V> node = findNode(key);
        if (node == null || !equal(node.value, value)) return false;
        unlinkBucket(node);
        unlinkOrder(node);
        size--;
        return true;
    }

    public boolean replace(K key, V oldValue, V newValue) {
        Node<K, V> node = findNode(key);
        if (node == null || !equal(node.value, oldValue)) return false;
        node.value = newValue;
        return true;
    }

    public V replace(K key, V value) {
        Node<K, V> node = findNode(key);
        if (node == null) return null;
        V previous = node.value;
        node.value = value;
        return previous;
    }

    @Override
    public void putAll(Map<? extends K, ? extends V> source) {
        for (Entry<? extends K, ? extends V> entry : source.entrySet()) {
            put(entry.getKey(), entry.getValue());
        }
    }

    @Override
    public void clear() {
        if (table != null) {
            for (int i = 0; i < table.length; i++) table[i] = null;
        }
        head = null;
        tail = null;
        size = 0;
    }

    @Override
    public Set<K> keySet() {
        return new KeySetView();
    }

    @Override
    public Collection<V> values() {
        return new ValuesView();
    }

    @Override
    public Set<Entry<K, V>> entrySet() {
        return new EntrySetView();
    }

    /**
     * 统一遍历基类：普通 HashMap 按 AOSP 桶序（table 下标 + 桶内链表），
     * LinkedHashMap 保持插入序（head/after）。
     */
    private abstract class TraversalIterator<T> implements Iterator<T> {
        private final boolean linked;
        private Node<K, V> next;
        private Node<K, V> last;
        private int index;

        TraversalIterator() {
            linked = HashMap.this.isLinkedIteration();
            if (linked) {
                next = head;
            } else {
                Node<K, V>[] tab = table;
                if (tab != null) {
                    while (index < tab.length && next == null) {
                        next = tab[index++];
                    }
                }
            }
        }

        @Override
        public boolean hasNext() {
            return next != null;
        }

        final Node<K, V> advance() {
            if (next == null) throw new NoSuchElementException();
            last = next;
            if (linked) {
                next = next.after;
            } else {
                next = next.next;
                Node<K, V>[] tab = table;
                if (next == null && tab != null) {
                    while (index < tab.length && next == null) {
                        next = tab[index++];
                    }
                }
            }
            return last;
        }

        @Override
        public void remove() {
            if (last == null) throw new IllegalStateException();
            unlinkBucket(last);
            unlinkOrder(last);
            size--;
            last = null;
        }
    }

    private final class KeySetView extends AbstractSet<K> {
        @Override
        public Iterator<K> iterator() {
            return new TraversalIterator<K>() {
                @Override
                public K next() {
                    return advance().key;
                }
            };
        }

        @Override
        public int size() {
            return HashMap.this.size;
        }

        @Override
        public boolean contains(Object key) {
            return containsKey(key);
        }

        @Override
        public boolean remove(Object key) {
            Node<K, V> node = removeNode(key);
            return node != null;
        }

        @Override
        public void clear() {
            HashMap.this.clear();
        }
    }

    private final class ValuesView extends AbstractCollection<V> {
        @Override
        public Iterator<V> iterator() {
            return new TraversalIterator<V>() {
                @Override
                public V next() {
                    return advance().value;
                }
            };
        }

        @Override
        public int size() {
            return HashMap.this.size;
        }

        @Override
        public boolean contains(Object value) {
            return containsValue(value);
        }

        @Override
        public void clear() {
            HashMap.this.clear();
        }
    }

    private final class EntrySetView extends AbstractSet<Entry<K, V>> {
        @Override
        public Iterator<Entry<K, V>> iterator() {
            return new TraversalIterator<Entry<K, V>>() {
                @Override
                public Entry<K, V> next() {
                    return new EntryImpl<K, V>(HashMap.this, advance());
                }
            };
        }

        @Override
        public int size() {
            return HashMap.this.size;
        }

        @Override
        public boolean contains(Object other) {
            if (!(other instanceof Entry)) return false;
            Entry<?, ?> entry = (Entry<?, ?>) other;
            Node<K, V> node = findNode(entry.getKey());
            return node != null && equal(node.value, entry.getValue());
        }

        @Override
        public void clear() {
            HashMap.this.clear();
        }
    }

    @Override
    public String toString() {
        StringBuilder result = new StringBuilder("{");
        boolean first = true;
        for (Entry<K, V> entry : entrySet()) {
            if (!first) result.append(", ");
            first = false;
            result.append(entry.getKey()).append('=').append(entry.getValue());
        }
        return result.append('}').toString();
    }

    private static final class EntryImpl<K, V> implements Entry<K, V> {
        private final HashMap<K, V> owner;
        private final Node<K, V> node;

        EntryImpl(HashMap<K, V> owner, Node<K, V> node) {
            this.owner = owner;
            this.node = node;
        }

        @Override
        public K getKey() {
            return node.key;
        }

        @Override
        public V getValue() {
            return node.value;
        }

        @Override
        public V setValue(V value) {
            V previous = node.value;
            node.value = value;
            return previous;
        }

        @Override
        public boolean equals(Object other) {
            if (!(other instanceof Entry)) return false;
            Entry<?, ?> entry = (Entry<?, ?>) other;
            return HashMap.equal(getKey(), entry.getKey()) &&
                HashMap.equal(getValue(), entry.getValue());
        }

        @Override
        public int hashCode() {
            K key = getKey();
            V value = getValue();
            return (key == null ? 0 : key.hashCode()) ^
                (value == null ? 0 : value.hashCode());
        }
    }

    /** AOSP HashMap 串行化：defaultWriteObject + 桶容量 + size + 逐项键值。 */
    private void writeObject(ObjectOutputStream s) throws IOException {
        s.defaultWriteObject();
        s.writeInt(table == null ? threshold : table.length);
        s.writeInt(size);
        for (Entry<K, V> entry : entrySet()) {
            s.writeObject(entry.getKey());
            s.writeObject(entry.getValue());
        }
    }

    private void readObject(ObjectInputStream s)
            throws IOException, ClassNotFoundException {
        s.defaultReadObject();
        int buckets = s.readInt();
        int mappings = s.readInt();
        if (mappings < 0) {
            throw new InvalidObjectException("Invalid size: " + mappings);
        }
        if (loadFactor <= 0 || Float.isNaN(loadFactor)) {
            loadFactor = DEFAULT_LOAD_FACTOR;
        }
        int needed = (int) (mappings / loadFactor) + 1;
        int cap = Math.max(buckets > 0 ? buckets : DEFAULT_CAPACITY, needed);
        if (cap > (1 << 30)) cap = 1 << 30;
        cap = tableSizeFor(cap);
        table = newNodeArray(cap);
        threshold = (int) (cap * loadFactor);
        if (threshold < 1) threshold = 1;
        for (int i = 0; i < mappings; i++) {
            @SuppressWarnings("unchecked")
            K key = (K) s.readObject();
            @SuppressWarnings("unchecked")
            V value = (V) s.readObject();
            put(key, value);
        }
    }

    static final int tableSizeFor(int cap) {
        int n = cap - 1;
        n |= n >>> 1;
        n |= n >>> 2;
        n |= n >>> 4;
        n |= n >>> 8;
        n |= n >>> 16;
        return (n < 0) ? 1 : (n >= 1 << 30) ? 1 << 30 : n + 1;
    }

    @Override
    public Object clone() {
        try {
            @SuppressWarnings("unchecked")
            HashMap<K, V> copy = (HashMap<K, V>) super.clone();
            if (table == null) {
                copy.table = null;
                copy.threshold = threshold;
            } else {
                copy.table = newNodeArray(table.length);
            }
            copy.head = null;
            copy.tail = null;
            copy.size = 0;
            for (Node<K, V> node = head; node != null; node = node.after) {
                copy.addNode(node.key, node.value, node.hash);
            }
            return copy;
        } catch (CloneNotSupportedException e) {
            throw new AssertionError(e);
        }
    }
}
