package java.util;

/** Guest-side HashSet，底层用 lib 版 HashMap。 */
public class HashSet<E> implements Set<E> {
    private final HashMap<E, Object> mMap = new HashMap<E, Object>();
    private static final Object PRESENT = new Object();

    public HashSet() {
    }

    public HashSet(int initialCapacity) {
    }

    public HashSet(int initialCapacity, float loadFactor) {
    }

    HashSet(int initialCapacity, float loadFactor, boolean dummy) {
    }

    public HashSet(Collection<? extends E> source) {
        addAll(source);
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
    public boolean add(E e) {
        return mMap.put(e, PRESENT) == null;
    }

    @Override
    public boolean remove(Object o) {
        return mMap.remove(o) != null;
    }

    @Override
    public void clear() {
        mMap.clear();
    }

    @Override
    public Iterator<E> iterator() {
        return mMap.keySet().iterator();
    }

    @Override
    public boolean containsAll(Collection<?> c) {
        for (Object o : c) {
            if (!contains(o)) return false;
        }
        return true;
    }

    @Override
    public boolean addAll(Collection<? extends E> c) {
        boolean changed = false;
        for (E e : c) changed |= add(e);
        return changed;
    }

    @Override
    public boolean removeAll(Collection<?> c) {
        boolean changed = false;
        for (Object o : c) changed |= remove(o);
        return changed;
    }

    @Override
    public boolean retainAll(Collection<?> c) {
        boolean changed = false;
        Object[] keys = mMap.keySet().toArray();
        for (int i = 0; i < keys.length; i++) {
            Object key = keys[i];
            if (!c.contains(key)) changed |= remove(key);
        }
        return changed;
    }

    @Override
    public Object[] toArray() {
        return mMap.keySet().toArray();
    }

    @Override
    @SuppressWarnings("unchecked")
    public <T> T[] toArray(T[] a) {
        return mMap.keySet().toArray(a);
    }
}
