package android.util;

import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.Map;

/** AOSP-compatible memory-bounded LRU cache. */
public class LruCache<K, V> {
    private static final class Node<K, V> {
        final K key;
        V value;
        Node<K, V> prev;
        Node<K, V> next;

        Node(K key, V value) {
            this.key = key;
            this.value = value;
        }
    }

    private final HashMap<K, Node<K, V>> map = new HashMap<K, Node<K, V>>();
    private Node<K, V> head;
    private Node<K, V> tail;
    private int size;
    private int maxSize;
    private int putCount;
    private int createCount;
    private int evictionCount;
    private int hitCount;
    private int missCount;

    public LruCache(int maxSize) {
        if (maxSize <= 0) {
            throw new IllegalArgumentException("maxSize <= 0");
        }
        this.maxSize = maxSize;
    }

    private void moveToTail(Node<K, V> node) {
        if (node == tail) return;
        unlink(node);
        appendTail(node);
    }

    private void unlink(Node<K, V> node) {
        if (node.prev != null) node.prev.next = node.next;
        else head = node.next;
        if (node.next != null) node.next.prev = node.prev;
        else tail = node.prev;
        node.prev = null;
        node.next = null;
    }

    private void appendTail(Node<K, V> node) {
        node.prev = tail;
        node.next = null;
        if (tail != null) tail.next = node;
        else head = node;
        tail = node;
    }

    public void resize(int maxSize) {
        if (maxSize <= 0) {
            throw new IllegalArgumentException("maxSize <= 0");
        }
        synchronized (this) {
            this.maxSize = maxSize;
        }
        trimToSize(maxSize);
    }

    public final V get(K key) {
        if (key == null) {
            throw new NullPointerException("key == null");
        }
        V mapValue;
        synchronized (this) {
            Node<K, V> node = map.get(key);
            if (node != null) {
                hitCount++;
                moveToTail(node);
                return node.value;
            }
            missCount++;
        }
        V createdValue = create(key);
        if (createdValue == null) {
            return null;
        }
        synchronized (this) {
            createCount++;
            Node<K, V> existing = map.get(key);
            if (existing != null) {
                mapValue = existing.value;
            } else {
                Node<K, V> node = new Node<K, V>(key, createdValue);
                map.put(key, node);
                appendTail(node);
                size += safeSizeOf(key, createdValue);
                mapValue = null;
            }
        }
        if (mapValue != null) {
            entryRemoved(false, key, createdValue, mapValue);
            return mapValue;
        }
        trimToSize(maxSize);
        return createdValue;
    }

    public final V put(K key, V value) {
        if (key == null || value == null) {
            throw new NullPointerException("key == null || value == null");
        }
        V previous;
        synchronized (this) {
            putCount++;
            Node<K, V> node = map.get(key);
            if (node != null) {
                previous = node.value;
                size -= safeSizeOf(key, previous);
                node.value = value;
                size += safeSizeOf(key, value);
                moveToTail(node);
            } else {
                previous = null;
                node = new Node<K, V>(key, value);
                map.put(key, node);
                appendTail(node);
                size += safeSizeOf(key, value);
            }
        }
        if (previous != null) {
            entryRemoved(false, key, previous, value);
        }
        trimToSize(maxSize);
        return previous;
    }

    public void trimToSize(int maxSize) {
        while (true) {
            K key;
            V value;
            synchronized (this) {
                if (size < 0 || (map.isEmpty() && size != 0)) {
                    throw new IllegalStateException(getClass().getName()
                            + ".sizeOf() is reporting inconsistent results!");
                }
                if (size <= maxSize || head == null) {
                    break;
                }
                Node<K, V> victim = head;
                key = victim.key;
                value = victim.value;
                unlink(victim);
                map.remove(key);
                size -= safeSizeOf(key, value);
                evictionCount++;
            }
            entryRemoved(true, key, value, null);
        }
    }

    public final V remove(K key) {
        if (key == null) {
            throw new NullPointerException("key == null");
        }
        V previous;
        synchronized (this) {
            Node<K, V> node = map.remove(key);
            if (node == null) {
                previous = null;
            } else {
                unlink(node);
                previous = node.value;
                size -= safeSizeOf(key, previous);
            }
        }
        if (previous != null) {
            entryRemoved(false, key, previous, null);
        }
        return previous;
    }

    protected void entryRemoved(boolean evicted, K key, V oldValue, V newValue) {
    }

    protected V create(K key) {
        return null;
    }

    private int safeSizeOf(K key, V value) {
        int result = sizeOf(key, value);
        if (result < 0) {
            throw new IllegalStateException("Negative size: " + key + "=" + value);
        }
        return result;
    }

    protected int sizeOf(K key, V value) {
        return 1;
    }

    public final void evictAll() {
        trimToSize(-1);
    }

    public final synchronized int size() {
        return size;
    }

    public final synchronized int maxSize() {
        return maxSize;
    }

    public final synchronized int hitCount() {
        return hitCount;
    }

    public final synchronized int missCount() {
        return missCount;
    }

    public final synchronized int createCount() {
        return createCount;
    }

    public final synchronized int putCount() {
        return putCount;
    }

    public final synchronized int evictionCount() {
        return evictionCount;
    }

    public final synchronized Map<K, V> snapshot() {
        LinkedHashMap<K, V> snapshot = new LinkedHashMap<K, V>();
        for (Node<K, V> node = head; node != null; node = node.next) {
            snapshot.put(node.key, node.value);
        }
        return snapshot;
    }

    @Override
    public final synchronized String toString() {
        int accesses = hitCount + missCount;
        int hitPercent = accesses != 0 ? (100 * hitCount / accesses) : 0;
        return String.format("LruCache[maxSize=%d,hits=%d,misses=%d,hitRate=%d%%]",
                maxSize, hitCount, missCount, hitPercent);
    }
}