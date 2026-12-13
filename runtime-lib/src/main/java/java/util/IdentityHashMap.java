package java.util;

/**
 * Guest 侧 java.util.IdentityHashMap（lib owner）。
 *
 * <p>按引用同一性比较键的 Map（AOSP/JDK 语义）：用条目列表 + 引用比较实现，
 * 语料里只做小规模存取，避免依赖 hashCode/equals。
 */
public class IdentityHashMap<K, V> extends AbstractMap<K, V> implements Map<K, V> {

    private final ArrayList<K> mKeys = new ArrayList<>();
    private final ArrayList<V> mValues = new ArrayList<>();

    public IdentityHashMap() {
    }

    public IdentityHashMap(int expectedMaxSize) {
    }

    public IdentityHashMap(Map<? extends K, ? extends V> m) {
        if (m != null) putAll(m);
    }

    private int indexOfKey(Object key) {
        for (int i = 0; i < mKeys.size(); i++) {
            if (mKeys.get(i) == key) return i;
        }
        return -1;
    }

    @Override
    public int size() {
        return mKeys.size();
    }

    @Override
    public boolean isEmpty() {
        return mKeys.isEmpty();
    }

    @Override
    public boolean containsKey(Object key) {
        return indexOfKey(key) >= 0;
    }

    @Override
    public boolean containsValue(Object value) {
        for (int i = 0; i < mValues.size(); i++) {
            V current = mValues.get(i);
            if (current == value || (current != null && current.equals(value))) return true;
        }
        return false;
    }

    @Override
    public V get(Object key) {
        int index = indexOfKey(key);
        return index >= 0 ? mValues.get(index) : null;
    }

    @Override
    public V put(K key, V value) {
        int index = indexOfKey(key);
        if (index >= 0) {
            V previous = mValues.get(index);
            mValues.set(index, value);
            return previous;
        }
        mKeys.add(key);
        mValues.add(value);
        return null;
    }

    @Override
    public V remove(Object key) {
        int index = indexOfKey(key);
        if (index < 0) return null;
        mKeys.remove(index);
        return mValues.remove(index);
    }

    @Override
    public void clear() {
        mKeys.clear();
        mValues.clear();
    }

    @Override
    public Collection<V> values() {
        ArrayList<V> values = new ArrayList<>();
        for (int i = 0; i < mValues.size(); i++) values.add(mValues.get(i));
        return values;
    }

    @Override
    public Set<K> keySet() {
        HashSet<K> keys = new HashSet<>();
        for (int i = 0; i < mKeys.size(); i++) keys.add(mKeys.get(i));
        return keys;
    }

    @Override
    public Set<Map.Entry<K, V>> entrySet() {
        HashSet<Map.Entry<K, V>> entries = new HashSet<>();
        for (int i = 0; i < mKeys.size(); i++) {
            entries.add(new SimpleEntry<>(mKeys.get(i), mValues.get(i)));
        }
        return entries;
    }
}
