package java.util;

/** Guest-side list interface. */
public interface List<E> extends Collection<E> {
    E get(int index);

    E set(int index, E element);

    void add(int index, E element);

    E remove(int index);

    int indexOf(Object o);

    int lastIndexOf(Object o);

    boolean addAll(int index, Collection<? extends E> c);

    default Iterator<E> iterator() {
        return new Iterator<E>() {
            private int cursor;
            private int last = -1;

            @Override
            public boolean hasNext() {
                return cursor < size();
            }

            @Override
            public E next() {
                if (!hasNext()) throw new java.util.NoSuchElementException();
                last = cursor;
                return get(cursor++);
            }

            @Override
            public void remove() {
                if (last < 0) throw new IllegalStateException();
                List.this.remove(last);
                cursor = last;
                last = -1;
            }
        };
    }

    default ListIterator<E> listIterator() {
        return listIterator(0);
    }

    default ListIterator<E> listIterator(final int index) {
        if (index < 0 || index > size()) {
            throw new IndexOutOfBoundsException();
        }
        return new ListIterator<E>() {
            private int cursor = index;
            private int last = -1;

            @Override
            public boolean hasNext() {
                return cursor < size();
            }

            @Override
            public E next() {
                if (!hasNext()) throw new java.util.NoSuchElementException();
                last = cursor;
                return get(cursor++);
            }

            @Override
            public boolean hasPrevious() {
                return cursor > 0;
            }

            @Override
            public E previous() {
                if (!hasPrevious()) throw new java.util.NoSuchElementException();
                last = --cursor;
                return get(cursor);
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
                if (last < 0) throw new IllegalStateException();
                List.this.remove(last);
                cursor = last;
                last = -1;
            }

            @Override
            public void set(E element) {
                if (last < 0) throw new IllegalStateException();
                List.this.set(last, element);
            }

            @Override
            public void add(E element) {
                List.this.add(cursor++, element);
                last = -1;
            }
        };
    }

    default List<E> subList(int fromIndex, int toIndex) {
        if (fromIndex < 0 || toIndex > size() || fromIndex > toIndex) {
            throw new IndexOutOfBoundsException();
        }
        List<E> copy = new ArrayList<E>();
        for (int i = fromIndex; i < toIndex; i++) copy.add(get(i));
        return copy;
    }

    default void replaceAll(java.util.function.UnaryOperator<E> operator) {
        for (int i = 0; i < size(); i++) set(i, operator.apply(get(i)));
    }

    default boolean removeIf(java.util.function.Predicate<? super E> filter) {
        boolean removed = false;
        Iterator<E> iterator = iterator();
        while (iterator.hasNext()) {
            if (filter.test(iterator.next())) {
                iterator.remove();
                removed = true;
            }
        }
        return removed;
    }

    @SuppressWarnings("unchecked")
    default void sort(Comparator<? super E> comparator) {
        Object[] items = toArray();
        Arrays.sort(items, (Comparator<Object>) (Comparator<?>) comparator);
        for (int i = 0; i < items.length; i++) set(i, (E) items[i]);
    }
}
