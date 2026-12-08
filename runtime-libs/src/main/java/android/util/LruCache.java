package android.util;

import java.util.HashMap;
import java.util.Map;

/** Android-compatible least-recently-used cache with size and eviction hooks. */
public class LruCache<K, V> {
    private final HashMap<K, V> map = new HashMap<>();
    private Object[] keys = new Object[16];
    private int size;
    private int keyCount;
    private int maxSize;
    private int putCount;
    private int createCount;
    private int evictionCount;
    private int hitCount;
    private int missCount;

    public LruCache(int maxSize) {
        if (maxSize <= 0) throw new IllegalArgumentException("maxSize <= 0");
        this.maxSize = maxSize;
    }

    public final V get(K key) {
        if (key == null) throw new NullPointerException("key == null");
        synchronized (this) {
            V value = map.get(key);
            if (value != null) {
                hitCount++;
                moveToTail(key);
                return value;
            }
            missCount++;
        }

        V created = create(key);
        if (created == null) return null;
        synchronized (this) {
            createCount++;
            V previous = map.put(key, created);
            size += safeSizeOf(key, created);
            if (previous != null) {
                size -= safeSizeOf(key, previous);
            } else {
                appendKey(key);
            }
            trimToSize(maxSize);
            return previous != null ? previous : created;
        }
    }

    public final V put(K key, V value) {
        if (key == null || value == null) {
            throw new NullPointerException("key == null || value == null");
        }
        synchronized (this) {
            putCount++;
            size += safeSizeOf(key, value);
            V previous = map.put(key, value);
            if (previous != null) {
                size -= safeSizeOf(key, previous);
                moveToTail(key);
            } else {
                appendKey(key);
            }
            trimToSize(maxSize);
            if (previous != null) entryRemoved(false, key, previous, value);
            return previous;
        }
    }

    public void resize(int maxSize) {
        if (maxSize <= 0) throw new IllegalArgumentException("maxSize <= 0");
        synchronized (this) {
            this.maxSize = maxSize;
            trimToSize(maxSize);
        }
    }

    public final V remove(K key) {
        if (key == null) throw new NullPointerException("key == null");
        synchronized (this) {
            V previous = map.remove(key);
            if (previous != null) {
                size -= safeSizeOf(key, previous);
                removeKey(key);
                entryRemoved(false, key, previous, null);
            }
            return previous;
        }
    }

    protected void entryRemoved(boolean evicted, K key, V oldValue, V newValue) {}

    protected V create(K key) {
        return null;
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
        return new HashMap<>(map);
    }

    @Override
    public final synchronized String toString() {
        return "LruCache[maxSize=" + maxSize + ",hits=" + hitCount
                + ",misses=" + missCount + ",evictions=" + evictionCount
                + ",size=" + size + "]";
    }

    private void trimToSize(int requestedSize) {
        while (size > requestedSize && size > 0) {
            @SuppressWarnings("unchecked")
            K key = (K) keys[0];
            V value = map.remove(key);
            if (value == null) {
                size = 0;
                break;
            }
            size -= safeSizeOf(key, value);
            removeKey(key);
            evictionCount++;
            entryRemoved(true, key, value, null);
        }
    }

    private int safeSizeOf(K key, V value) {
        int result = sizeOf(key, value);
        if (result < 0) throw new IllegalStateException("negative size: " + key + "=" + value);
        return result;
    }

    private int findKey(Object key) {
        for (int index = 0; index < keyCount; index++) {
            Object candidate = keys[index];
            if (candidate == key || (candidate != null && candidate.equals(key))) {
                return index;
            }
        }
        return -1;
    }

    private void appendKey(K key) {
        ensureKeyCapacity();
        keys[keyCount++] = key;
    }

    private void moveToTail(K key) {
        int index = findKey(key);
        if (index < 0 || index == keyCount - 1) return;
        removeKeyAt(index);
        appendKey(key);
    }

    private void removeKey(K key) {
        int index = findKey(key);
        if (index >= 0) removeKeyAt(index);
    }

    private void removeKeyAt(int index) {
        int moved = keyCount - index - 1;
        if (moved > 0) System.arraycopy(keys, index + 1, keys, index, moved);
        keys[--keyCount] = null;
    }

    private void ensureKeyCapacity() {
        if (keyCount < keys.length) return;
        Object[] expanded = new Object[keys.length * 2];
        System.arraycopy(keys, 0, expanded, 0, keyCount);
        keys = expanded;
    }
}
