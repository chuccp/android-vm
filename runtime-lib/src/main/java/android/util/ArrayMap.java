package android.util;

import java.util.Collection;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;

/** Guest side android.util.ArrayMap backed by a compact linked map. */
public class ArrayMap<K, V> implements Map<K, V> {
    private final LinkedHashMap<K, V> mMap = new LinkedHashMap<K, V>();

    public ArrayMap() {
    }

    public ArrayMap(int capacity) {
        this();
    }

    public ArrayMap(ArrayMap<K, V> map) {
        if (map != null) putAll(map);
    }

    @Override public int size() { return mMap.size(); }
    @Override public boolean isEmpty() { return mMap.isEmpty(); }
    @Override public boolean containsKey(Object key) { return mMap.containsKey(key); }
    @Override public boolean containsValue(Object value) { return mMap.containsValue(value); }
    @Override public V get(Object key) { return mMap.get(key); }
    @Override public V put(K key, V value) { return mMap.put(key, value); }
    @Override public V remove(Object key) { return mMap.remove(key); }
    @Override public void putAll(Map<? extends K, ? extends V> map) { mMap.putAll(map); }
    @Override public void clear() { mMap.clear(); }
    @Override public Set<K> keySet() { return mMap.keySet(); }
    @Override public Collection<V> values() { return mMap.values(); }
    @Override public Set<Entry<K, V>> entrySet() { return mMap.entrySet(); }

    public K keyAt(int index) {
        int i = 0;
        for (K k : mMap.keySet()) {
            if (i++ == index) return k;
        }
        throw new ArrayIndexOutOfBoundsException(index);
    }

    public V valueAt(int index) {
        int i = 0;
        for (V v : mMap.values()) {
            if (i++ == index) return v;
        }
        throw new ArrayIndexOutOfBoundsException(index);
    }

    public V setValueAt(int index, V value) {
        int i = 0;
        for (Entry<K, V> e : mMap.entrySet()) {
            if (i++ == index) return e.setValue(value);
        }
        throw new ArrayIndexOutOfBoundsException(index);
    }

    public int indexOfKey(Object key) {
        if (key == null) return -1;
        int i = 0;
        for (K k : mMap.keySet()) {
            if (k == key || k.equals(key)) return i;
            i++;
        }
        return -1;
    }

    public int indexOfValue(V value) {
        int i = 0;
        for (V v : mMap.values()) {
            if (v == value || (v != null && v.equals(value))) return i;
            i++;
        }
        return -1;
    }

    public void removeAt(int index) {
        K key = keyAt(index);
        mMap.remove(key);
    }

    public void ensureCapacity(int minimumCapacity) {
    }
}
