package java.util;

/** Guest 侧 java.util.AbstractMap（lib owner，最小面）。 */
public abstract class AbstractMap<K, V> implements Map<K, V> {

    protected AbstractMap() {
    }

    public void putAll(Map<? extends K, ? extends V> m) {
        if (m == null) return;
        Iterator<? extends Map.Entry<? extends K, ? extends V>> it = m.entrySet().iterator();
        while (it.hasNext()) {
            Map.Entry<? extends K, ? extends V> entry = it.next();
            put(entry.getKey(), entry.getValue());
        }
    }

    /** 最小 Entry 实现（IdentityHashMap.entrySet 使用）。 */
    public static class SimpleEntry<K, V> implements Map.Entry<K, V> {
        private final K mKey;
        private V mValue;

        public SimpleEntry(K key, V value) {
            mKey = key;
            mValue = value;
        }

        @Override
        public K getKey() {
            return mKey;
        }

        @Override
        public V getValue() {
            return mValue;
        }

        @Override
        public V setValue(V value) {
            V previous = mValue;
            mValue = value;
            return previous;
        }
    }
}
