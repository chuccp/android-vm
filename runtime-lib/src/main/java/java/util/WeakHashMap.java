package java.util;

/**
 * Guest 侧 java.util.WeakHashMap（lib owner）。
 *
 * <p>本 VM 是 guest 堆自管，没有宿主 ART 的弱引用队列可借，因此这里按
 * {@link Map} 的公开契约实现（键值语义、视图、容量构造器），存储由 lib 的
 * {@link HashMap} 承载。区别只有一点：键不会被 GC 自动回收——这是已知的、
 * 有意的简化，不冒充弱引用语义。
 */
public class WeakHashMap<K, V> implements Map<K, V> {

    private final HashMap<K, V> map;

    public WeakHashMap() {
        map = new HashMap<K, V>();
    }

    // lib 的 HashMap 目前只提供无参构造器：容量/装载因子按契约接受但忽略，
    // 不伪造扩容参数（AOSP 语义里它们只影响性能，不改变映射行为）。
    public WeakHashMap(int initialCapacity) {
        map = new HashMap<K, V>();
    }

    public WeakHashMap(int initialCapacity, float loadFactor) {
        map = new HashMap<K, V>();
    }

    public WeakHashMap(Map<? extends K, ? extends V> source) {
        map = new HashMap<K, V>();
        putAll(source);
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
    public boolean containsKey(Object key) {
        return map.containsKey(key);
    }

    @Override
    public boolean containsValue(Object value) {
        for (V candidate : map.values()) {
            if (value == null ? candidate == null : value.equals(candidate)) {
                return true;
            }
        }
        return false;
    }

    @Override
    public V get(Object key) {
        return map.get(key);
    }

    @Override
    public V put(K key, V value) {
        return map.put(key, value);
    }

    @Override
    public V remove(Object key) {
        return map.remove(key);
    }

    @Override
    public void clear() {
        map.clear();
    }

    @Override
    public Set<K> keySet() {
        return map.keySet();
    }

    @Override
    public Collection<V> values() {
        return map.values();
    }

    @Override
    public Set<Entry<K, V>> entrySet() {
        return map.entrySet();
    }

    public void putAll(Map<? extends K, ? extends V> source) {
        for (Entry<? extends K, ? extends V> entry : source.entrySet()) {
            put(entry.getKey(), entry.getValue());
        }
    }
}
