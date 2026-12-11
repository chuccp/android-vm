package java.util.concurrent;

import java.io.Serializable;
import java.util.Collection;
import java.util.Iterator;
import java.util.Set;

/** Set semantics backed by the Guest-VM copy-on-write list. */
public class CopyOnWriteArraySet<E> implements Set<E>, Serializable {
    private static final long serialVersionUID = 5457747651344034263L;

    private final CopyOnWriteArrayList<E> values;

    public CopyOnWriteArraySet() {
        values = new CopyOnWriteArrayList<E>();
    }

    public CopyOnWriteArraySet(Collection<? extends E> source) {
        values = new CopyOnWriteArrayList<E>();
        addAll(source);
    }

    @Override
    public int size() {
        return values.size();
    }

    @Override
    public boolean isEmpty() {
        return values.isEmpty();
    }

    @Override
    public boolean contains(Object value) {
        return values.contains(value);
    }

    @Override
    public Object[] toArray() {
        return values.toArray();
    }

    @Override
    public <T> T[] toArray(T[] destination) {
        return values.toArray(destination);
    }

    @Override
    public Iterator<E> iterator() {
        return values.iterator();
    }

    @Override
    public boolean add(E value) {
        return values.addIfAbsent(value);
    }

    @Override
    public boolean remove(Object value) {
        return values.remove(value);
    }

    @Override
    public boolean containsAll(Collection<?> source) {
        for (Object value : source) {
            if (!contains(value)) return false;
        }
        return true;
    }

    @Override
    public boolean addAll(Collection<? extends E> source) {
        return values.addAllAbsent(source) > 0;
    }

    @Override
    public boolean removeAll(Collection<?> source) {
        return values.removeAll(source);
    }

    @Override
    public boolean retainAll(Collection<?> source) {
        return values.retainAll(source);
    }

    @Override
    public void clear() {
        values.clear();
    }

    @Override
    public boolean equals(Object other) {
        if (other == this) return true;
        if (!(other instanceof Set)) return false;
        Set<?> that = (Set<?>) other;
        if (that.size() != size()) return false;
        return containsAll(that);
    }

    @Override
    public int hashCode() {
        int hash = 0;
        for (E value : values) hash += value == null ? 0 : value.hashCode();
        return hash;
    }

    @Override
    public String toString() {
        return values.toString();
    }
}
