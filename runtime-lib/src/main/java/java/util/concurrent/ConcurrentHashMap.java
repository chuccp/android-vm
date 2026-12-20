package java.util.concurrent;

import java.io.Serializable;
import java.util.Collection;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;
import java.util.function.BiFunction;
import java.util.function.Function;

public class ConcurrentHashMap<K, V>
        implements ConcurrentMap<K, V>, Serializable {
    private final HashMap<K, V> map;

    public ConcurrentHashMap() {
        map = new HashMap<K, V>();
    }

    public ConcurrentHashMap(int initialCapacity) {
        if (initialCapacity < 0) {
            throw new IllegalArgumentException();
        }
        map = new HashMap<K, V>(initialCapacity < 1 ? 1 : initialCapacity);
    }

    public ConcurrentHashMap(int initialCapacity, float loadFactor) {
        if (initialCapacity < 0 || loadFactor <= 0 || Float.isNaN(loadFactor)) {
            throw new IllegalArgumentException();
        }
        map = new HashMap<K, V>(initialCapacity < 1 ? 1 : initialCapacity, loadFactor);
    }

    public ConcurrentHashMap(Map<? extends K, ? extends V> source) {
        map = new HashMap<K, V>(Math.max(16, source.size() * 2));
        putAll(source);
    }

    public ConcurrentHashMap(int initialCapacity, float loadFactor,
                             int concurrencyLevel) {
        this(initialCapacity, loadFactor);
    }

    @Override
    public synchronized int size() {
        return map.size();
    }

    @Override
    public synchronized boolean isEmpty() {
        return map.isEmpty();
    }

    @Override
    public synchronized boolean containsKey(Object key) {
        return key != null && map.containsKey(key);
    }

    @Override
    public synchronized boolean containsValue(Object value) {
        return value != null && map.containsValue(value);
    }

    public boolean contains(Object value) {
        return containsValue(value);
    }

    @Override
    public synchronized V get(Object key) {
        return key == null ? null : map.get(key);
    }

    public synchronized V getOrDefault(Object key, V defaultValue) {
        V value = get(key);
        return value == null ? defaultValue : value;
    }

    @Override
    public synchronized V put(K key, V value) {
        if (key == null || value == null) throw new NullPointerException();
        return map.put(key, value);
    }

    @Override
    public synchronized V putIfAbsent(K key, V value) {
        if (key == null || value == null) throw new NullPointerException();
        V previous = map.get(key);
        if (previous == null) map.put(key, value);
        return previous;
    }

    @Override
    public synchronized V remove(Object key) {
        if (key == null) return null;
        return map.remove(key);
    }

    @Override
    public synchronized boolean remove(Object key, Object value) {
        if (key == null || value == null) return false;
        return map.remove(key, value);
    }

    @Override
    public synchronized boolean replace(K key, V oldValue, V newValue) {
        if (key == null || oldValue == null || newValue == null) return false;
        return map.replace(key, oldValue, newValue);
    }

    @Override
    public synchronized V replace(K key, V value) {
        if (key == null || value == null) throw new NullPointerException();
        return map.replace(key, value);
    }

    public synchronized V computeIfAbsent(
            K key,
            Function<? super K, ? extends V> mappingFunction) {
        if (key == null || mappingFunction == null) throw new NullPointerException();
        V previous = map.get(key);
        if (previous != null) return previous;
        V computed = mappingFunction.apply(key);
        if (computed != null) map.put(key, computed);
        return computed;
    }

    public synchronized V computeIfPresent(
            K key,
            BiFunction<? super K, ? super V, ? extends V> remappingFunction) {
        if (key == null || remappingFunction == null) throw new NullPointerException();
        V previous = map.get(key);
        if (previous == null) return null;
        V computed = remappingFunction.apply(key, previous);
        if (computed == null) map.remove(key); else map.put(key, computed);
        return computed;
    }

    public synchronized V compute(
            K key,
            BiFunction<? super K, ? super V, ? extends V> remappingFunction) {
        if (key == null || remappingFunction == null) throw new NullPointerException();
        V computed = remappingFunction.apply(key, map.get(key));
        if (computed == null) map.remove(key); else map.put(key, computed);
        return computed;
    }

    public synchronized V merge(
            K key,
            V value,
            BiFunction<? super V, ? super V, ? extends V> remappingFunction) {
        if (key == null || value == null || remappingFunction == null) {
            throw new NullPointerException();
        }
        V previous = map.get(key);
        V computed = previous == null ? value : remappingFunction.apply(previous, value);
        if (computed == null) map.remove(key); else map.put(key, computed);
        return computed;
    }

    @Override
    public synchronized void putAll(Map<? extends K, ? extends V> source) {
        for (Entry<? extends K, ? extends V> entry : source.entrySet()) {
            put(entry.getKey(), entry.getValue());
        }
    }

    @Override
    public synchronized void clear() {
        map.clear();
    }

    @Override
    public synchronized Set<K> keySet() {
        HashSet<K> result = new HashSet<K>(map.size() * 2);
        for (K key : map.keySet()) result.add(key);
        return result;
    }

    @Override
    public synchronized Collection<V> values() {
        HashSet<V> result = new HashSet<V>(map.size() * 2);
        for (V value : map.values()) result.add(value);
        return result;
    }

    @Override
    public synchronized Set<Entry<K, V>> entrySet() {
        HashSet<Entry<K, V>> result = new HashSet<Entry<K, V>>(map.size() * 2);
        for (Entry<K, V> entry : map.entrySet()) {
            result.add(new EntryImpl<K, V>(entry.getKey(), entry.getValue()));
        }
        return result;
    }

    public synchronized long mappingCount() {
        return map.size();
    }

    @Override
    public synchronized String toString() {
        return map.toString();
    }

    private static boolean equal(Object left, Object right) {
        return left == right || (left != null && left.equals(right));
    }

    private static final class EntryImpl<K, V> implements Entry<K, V> {
        private final K key;
        private V value;

        EntryImpl(K key, V value) {
            this.key = key;
            this.value = value;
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
        public V setValue(V value) {
            V previous = this.value;
            this.value = value;
            return previous;
        }

        @Override
        public boolean equals(Object other) {
            if (!(other instanceof Entry)) return false;
            Entry<?, ?> entry = (Entry<?, ?>) other;
            return equal(key, entry.getKey()) && equal(value, entry.getValue());
        }

        @Override
        public int hashCode() {
            return (key == null ? 0 : key.hashCode()) ^
                    (value == null ? 0 : value.hashCode());
        }
    }

    public synchronized java.util.Enumeration<K> keys() {
        return java.util.Collections.enumeration(keySet());
    }

    public synchronized java.util.Enumeration<V> elements() {
        return java.util.Collections.enumeration(values());
    }

    @Override
    public synchronized void forEach(java.util.function.BiConsumer<? super K, ? super V> action) {
        java.util.Objects.requireNonNull(action);
        for (Entry<K, V> entry : map.entrySet()) {
            action.accept(entry.getKey(), entry.getValue());
        }
    }

    @Override
    public synchronized void replaceAll(
            java.util.function.BiFunction<? super K, ? super V, ? extends V> fn) {
        java.util.Objects.requireNonNull(fn);
        for (Entry<K, V> entry : map.entrySet()) {
            entry.setValue(fn.apply(entry.getKey(), entry.getValue()));
        }
    }

    public static class KeySetView<K, V> extends java.util.AbstractSet<K> {
        private final HashSet<K> keys = new HashSet<K>();

        public KeySetView() {}

        @Override public java.util.Iterator<K> iterator() { return keys.iterator(); }
        @Override public int size() { return keys.size(); }
        @Override public boolean add(K k) { return keys.add(k); }
        @Override public boolean remove(Object o) { return keys.remove(o); }
        @Override public boolean contains(Object o) { return keys.contains(o); }
        @Override public void clear() { keys.clear(); }
    }

    public static <K> KeySetView<K, Boolean> newKeySet() {
        return new KeySetView<K, Boolean>();
    }
}
