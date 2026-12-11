package java.util.concurrent;

import java.io.Serializable;
import java.util.Collection;
import java.util.Comparator;
import java.util.Iterator;
import java.util.List;
import java.util.ListIterator;
import java.util.NoSuchElementException;
import java.util.RandomAccess;
import java.util.function.Predicate;
import java.util.function.UnaryOperator;

/**
 * Guest-VM copy-on-write list.
 *
 * <p>Mutators replace the volatile snapshot under one VM monitor. Iterators
 * read a stable snapshot and therefore never observe concurrent mutation.
 */
public class CopyOnWriteArrayList<E>
        implements List<E>, RandomAccess, Cloneable, Serializable {
    private static final long serialVersionUID = 8673264195747942595L;
    private static final Object[] EMPTY = new Object[0];

    private final Object lock = new Object();
    private volatile Object[] array;

    public CopyOnWriteArrayList() {
        array = EMPTY;
    }

    public CopyOnWriteArrayList(Collection<? extends E> source) {
        array = source.toArray();
    }

    public CopyOnWriteArrayList(E[] source) {
        Object[] copy = new Object[source.length];
        System.arraycopy(source, 0, copy, 0, source.length);
        array = copy;
    }

    private Object[] snapshot() {
        return array;
    }

    private void setArray(Object[] next) {
        array = next;
    }

    @Override
    public int size() {
        return snapshot().length;
    }

    @Override
    public boolean isEmpty() {
        return snapshot().length == 0;
    }

    private static boolean eq(Object left, Object right) {
        return left == right || (left != null && left.equals(right));
    }

    private int indexOf(Object value, Object[] source, int start) {
        for (int index = start; index < source.length; index++) {
            if (eq(value, source[index])) return index;
        }
        return -1;
    }

    @Override
    public boolean contains(Object value) {
        return indexOf(value, snapshot(), 0) >= 0;
    }

    @Override
    public int indexOf(Object value) {
        return indexOf(value, snapshot(), 0);
    }

    @Override
    public int lastIndexOf(Object value) {
        Object[] source = snapshot();
        for (int index = source.length - 1; index >= 0; index--) {
            if (eq(value, source[index])) return index;
        }
        return -1;
    }

    @Override
    public Object[] toArray() {
        Object[] source = snapshot();
        Object[] result = new Object[source.length];
        System.arraycopy(source, 0, result, 0, source.length);
        return result;
    }

    @Override
    @SuppressWarnings("unchecked")
    public <T> T[] toArray(T[] destination) {
        Object[] source = snapshot();
        if (destination.length < source.length) {
            return (T[]) java.lang.reflect.Array.newInstance(
                    destination.getClass().getComponentType(), source.length);
        }
        System.arraycopy(source, 0, destination, 0, source.length);
        if (destination.length > source.length) destination[source.length] = null;
        return destination;
    }

    @Override
    @SuppressWarnings("unchecked")
    public E get(int index) {
        return (E) snapshot()[index];
    }

    @Override
    @SuppressWarnings("unchecked")
    public E set(int index, E value) {
        synchronized (lock) {
            Object[] source = snapshot();
            E previous = (E) source[index];
            if (previous != value) {
                Object[] copy = source.clone();
                copy[index] = value;
                setArray(copy);
            }
            return previous;
        }
    }

    @Override
    public boolean add(E value) {
        synchronized (lock) {
            Object[] source = snapshot();
            Object[] copy = new Object[source.length + 1];
            System.arraycopy(source, 0, copy, 0, source.length);
            copy[source.length] = value;
            setArray(copy);
            return true;
        }
    }

    @Override
    public void add(int index, E value) {
        synchronized (lock) {
            Object[] source = snapshot();
            if (index < 0 || index > source.length) {
                throw new IndexOutOfBoundsException("index " + index);
            }
            Object[] copy = new Object[source.length + 1];
            System.arraycopy(source, 0, copy, 0, index);
            copy[index] = value;
            System.arraycopy(source, index, copy, index + 1, source.length - index);
            setArray(copy);
        }
    }

    public boolean addIfAbsent(E value) {
        synchronized (lock) {
            Object[] source = snapshot();
            if (indexOf(value, source, 0) >= 0) return false;
            Object[] copy = new Object[source.length + 1];
            System.arraycopy(source, 0, copy, 0, source.length);
            copy[source.length] = value;
            setArray(copy);
            return true;
        }
    }

    public int addAllAbsent(Collection<? extends E> values) {
        synchronized (lock) {
            Object[] source = snapshot();
            Object[] additions = values.toArray();
            Object[] copy = source.clone();
            int added = 0;
            for (Object value : additions) {
                if (indexOf(value, copy, 0) < 0) {
                    Object[] grown = new Object[copy.length + 1];
                    System.arraycopy(copy, 0, grown, 0, copy.length);
                    grown[copy.length] = value;
                    copy = grown;
                    added++;
                }
            }
            if (added != 0) setArray(copy);
            return added;
        }
    }

    @Override
    @SuppressWarnings("unchecked")
    public E remove(int index) {
        synchronized (lock) {
            Object[] source = snapshot();
            E previous = (E) source[index];
            Object[] copy = new Object[source.length - 1];
            System.arraycopy(source, 0, copy, 0, index);
            System.arraycopy(source, index + 1, copy, index, source.length - index - 1);
            setArray(copy);
            return previous;
        }
    }

    @Override
    public boolean remove(Object value) {
        synchronized (lock) {
            Object[] source = snapshot();
            int index = indexOf(value, source, 0);
            if (index < 0) return false;
            Object[] copy = new Object[source.length - 1];
            System.arraycopy(source, 0, copy, 0, index);
            System.arraycopy(source, index + 1, copy, index, source.length - index - 1);
            setArray(copy);
            return true;
        }
    }

    @Override
    public boolean addAll(Collection<? extends E> values) {
        Object[] additions = values.toArray();
        if (additions.length == 0) return false;
        synchronized (lock) {
            Object[] source = snapshot();
            Object[] copy = new Object[source.length + additions.length];
            System.arraycopy(source, 0, copy, 0, source.length);
            System.arraycopy(additions, 0, copy, source.length, additions.length);
            setArray(copy);
            return true;
        }
    }

    @Override
    public boolean addAll(int index, Collection<? extends E> values) {
        Object[] additions = values.toArray();
        if (additions.length == 0) {
            if (index < 0 || index > size()) throw new IndexOutOfBoundsException();
            return false;
        }
        synchronized (lock) {
            Object[] source = snapshot();
            if (index < 0 || index > source.length) {
                throw new IndexOutOfBoundsException("index " + index);
            }
            Object[] copy = new Object[source.length + additions.length];
            System.arraycopy(source, 0, copy, 0, index);
            System.arraycopy(additions, 0, copy, index, additions.length);
            System.arraycopy(
                    source, index, copy, index + additions.length, source.length - index);
            setArray(copy);
            return true;
        }
    }

    @Override
    public boolean containsAll(Collection<?> values) {
        for (Object value : values) {
            if (!contains(value)) return false;
        }
        return true;
    }

    @Override
    public boolean removeAll(Collection<?> values) {
        if (values.isEmpty()) return false;
        synchronized (lock) {
            Object[] source = snapshot();
            Object[] copy = new Object[source.length];
            int count = 0;
            for (Object value : source) {
                if (!values.contains(value)) copy[count++] = value;
            }
            if (count == source.length) return false;
            setArray(trim(copy, count));
            return true;
        }
    }

    @Override
    public boolean retainAll(Collection<?> values) {
        synchronized (lock) {
            Object[] source = snapshot();
            Object[] copy = new Object[source.length];
            int count = 0;
            for (Object value : source) {
                if (values.contains(value)) copy[count++] = value;
            }
            if (count == source.length) return false;
            setArray(trim(copy, count));
            return true;
        }
    }

    @Override
    public void clear() {
        synchronized (lock) {
            setArray(EMPTY);
        }
    }

    @Override
    public boolean removeIf(Predicate<? super E> filter) {
        synchronized (lock) {
            Object[] source = snapshot();
            Object[] copy = new Object[source.length];
            int count = 0;
            for (Object value : source) {
                if (!filter.test(cast(value))) copy[count++] = value;
            }
            if (count == source.length) return false;
            setArray(trim(copy, count));
            return true;
        }
    }

    @Override
    @SuppressWarnings("unchecked")
    public void replaceAll(UnaryOperator<E> operator) {
        synchronized (lock) {
            Object[] source = snapshot();
            Object[] copy = new Object[source.length];
            for (int index = 0; index < source.length; index++) {
                copy[index] = operator.apply((E) source[index]);
            }
            setArray(copy);
        }
    }

    @Override
    public void sort(Comparator<? super E> comparator) {
        synchronized (lock) {
            Object[] copy = snapshot().clone();
            java.util.Arrays.sort(copy, (Comparator<Object>) comparator);
            setArray(copy);
        }
    }

    @Override
    public Iterator<E> iterator() {
        return new SnapshotIterator<E>(snapshot(), 0);
    }

    @Override
    public ListIterator<E> listIterator() {
        return new SnapshotIterator<E>(snapshot(), 0);
    }

    @Override
    public ListIterator<E> listIterator(int index) {
        Object[] source = snapshot();
        if (index < 0 || index > source.length) {
            throw new IndexOutOfBoundsException("index " + index);
        }
        return new SnapshotIterator<E>(source, index);
    }

    @Override
    public List<E> subList(int fromIndex, int toIndex) {
        Object[] source = snapshot();
        if (fromIndex < 0 || toIndex > source.length || fromIndex > toIndex) {
            throw new IndexOutOfBoundsException();
        }
        Object[] copy = new Object[toIndex - fromIndex];
        System.arraycopy(source, fromIndex, copy, 0, copy.length);
        return new CopyOnWriteArrayList<E>(copyArray(copy));
    }

    @Override
    public Object clone() {
        return new CopyOnWriteArrayList<E>(copyArray(snapshot()));
    }

    @Override
    public boolean equals(Object other) {
        if (other == this) return true;
        if (!(other instanceof List)) return false;
        Iterator<E> left = iterator();
        Iterator<?> right = ((List<?>) other).iterator();
        while (left.hasNext() && right.hasNext()) {
            if (!eq(left.next(), right.next())) return false;
        }
        return !left.hasNext() && !right.hasNext();
    }

    @Override
    public int hashCode() {
        int hash = 1;
        for (E value : this) hash = 31 * hash + (value == null ? 0 : value.hashCode());
        return hash;
    }

    @Override
    public String toString() {
        Iterator<E> values = iterator();
        if (!values.hasNext()) return "[]";
        StringBuilder result = new StringBuilder("[").append(values.next());
        while (values.hasNext()) result.append(", ").append(values.next());
        return result.append(']').toString();
    }

    @SuppressWarnings("unchecked")
    private E cast(Object value) {
        return (E) value;
    }

    private static Object[] trim(Object[] source, int length) {
        Object[] result = new Object[length];
        System.arraycopy(source, 0, result, 0, length);
        return result;
    }

    @SuppressWarnings("unchecked")
    private static <E> E[] copyArray(Object[] source) {
        Object[] copy = new Object[source.length];
        System.arraycopy(source, 0, copy, 0, source.length);
        return (E[]) copy;
    }

    private static final class SnapshotIterator<E> implements ListIterator<E> {
        private final Object[] snapshot;
        private int cursor;

        SnapshotIterator(Object[] snapshot, int cursor) {
            this.snapshot = snapshot;
            this.cursor = cursor;
        }

        @Override
        public boolean hasNext() {
            return cursor < snapshot.length;
        }

        @Override
        @SuppressWarnings("unchecked")
        public E next() {
            if (!hasNext()) throw new NoSuchElementException();
            return (E) snapshot[cursor++];
        }

        @Override
        public boolean hasPrevious() {
            return cursor > 0;
        }

        @Override
        @SuppressWarnings("unchecked")
        public E previous() {
            if (!hasPrevious()) throw new NoSuchElementException();
            return (E) snapshot[--cursor];
        }

        @Override
        public int nextIndex() {
            return cursor;
        }

        @Override
        public int previousIndex() {
            return cursor - 1;
        }

        @Override
        public void remove() {
            throw new UnsupportedOperationException();
        }

        @Override
        public void set(E value) {
            throw new UnsupportedOperationException();
        }

        @Override
        public void add(E value) {
            throw new UnsupportedOperationException();
        }
    }
}
