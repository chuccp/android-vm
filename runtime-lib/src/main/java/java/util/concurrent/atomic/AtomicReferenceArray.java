package java.util.concurrent.atomic;

import java.io.Serializable;
import java.util.function.BinaryOperator;
import java.util.function.UnaryOperator;

/** Object array whose elements use VM-owned atomic semantics. */
public class AtomicReferenceArray<E> implements Serializable {
    private static final long serialVersionUID = -6209656149925076980L;

    private final Object[] array;

    public AtomicReferenceArray(int length) {
        if (length < 0) throw new IllegalArgumentException("length");
        array = new Object[length];
    }

    public AtomicReferenceArray(E[] source) {
        if (source == null) throw new NullPointerException("array");
        array = new Object[source.length];
        System.arraycopy(source, 0, array, 0, source.length);
    }

    public final int length() {
        return array.length;
    }

    @SuppressWarnings("unchecked")
    public final E get(int index) {
        return (E) array[index];
    }

    public final void set(int index, E newValue) {
        array[index] = newValue;
    }

    public final void lazySet(int index, E newValue) {
        setRelease(index, newValue);
    }

    public final E getAndSet(int index, E newValue) {
        synchronized (array) {
            E previous = get(index);
            set(index, newValue);
            return previous;
        }
    }

    public final boolean compareAndSet(int index, E expectedValue, E newValue) {
        synchronized (array) {
            if (array[index] != expectedValue) return false;
            array[index] = newValue;
            return true;
        }
    }

    public final boolean weakCompareAndSet(
            int index, E expectedValue, E newValue) {
        return compareAndSet(index, expectedValue, newValue);
    }

    public final boolean weakCompareAndSetPlain(
            int index, E expectedValue, E newValue) {
        return compareAndSet(index, expectedValue, newValue);
    }

    public final boolean weakCompareAndSetAcquire(
            int index, E expectedValue, E newValue) {
        return compareAndSet(index, expectedValue, newValue);
    }

    public final boolean weakCompareAndSetRelease(
            int index, E expectedValue, E newValue) {
        return compareAndSet(index, expectedValue, newValue);
    }

    public final E compareAndExchange(
            int index, E expectedValue, E newValue) {
        while (true) {
            E current = get(index);
            if (current != expectedValue) return current;
            if (compareAndSet(index, current, newValue)) return expectedValue;
        }
    }

    public final E compareAndExchangeAcquire(
            int index, E expectedValue, E newValue) {
        return compareAndExchange(index, expectedValue, newValue);
    }

    public final E compareAndExchangeRelease(
            int index, E expectedValue, E newValue) {
        return compareAndExchange(index, expectedValue, newValue);
    }

    @SuppressWarnings("unchecked")
    public final E getPlain(int index) {
        return (E) array[index];
    }

    public final void setPlain(int index, E newValue) {
        array[index] = newValue;
    }

    @SuppressWarnings("unchecked")
    public final E getOpaque(int index) {
        return (E) array[index];
    }

    public final void setOpaque(int index, E newValue) {
        array[index] = newValue;
    }

    public final E getAcquire(int index) {
        return get(index);
    }

    public final void setRelease(int index, E newValue) {
        set(index, newValue);
    }

    public final E getAndUpdate(int index, UnaryOperator<E> updateFunction) {
        E previous;
        E next;
        do {
            previous = get(index);
            next = updateFunction.apply(previous);
        } while (!compareAndSet(index, previous, next));
        return previous;
    }

    public final E updateAndGet(int index, UnaryOperator<E> updateFunction) {
        E previous;
        E next;
        do {
            previous = get(index);
            next = updateFunction.apply(previous);
        } while (!compareAndSet(index, previous, next));
        return next;
    }

    public final E getAndAccumulate(
            int index, E update, BinaryOperator<E> accumulatorFunction) {
        E previous;
        E next;
        do {
            previous = get(index);
            next = accumulatorFunction.apply(previous, update);
        } while (!compareAndSet(index, previous, next));
        return previous;
    }

    public final E accumulateAndGet(
            int index, E update, BinaryOperator<E> accumulatorFunction) {
        E previous;
        E next;
        do {
            previous = get(index);
            next = accumulatorFunction.apply(previous, update);
        } while (!compareAndSet(index, previous, next));
        return next;
    }

    @SuppressWarnings("unchecked")
    public final E[] getArray() {
        return (E[]) array;
    }

    @Override
    public String toString() {
        int maximum = array.length - 1;
        if (maximum < 0) return "[]";
        StringBuilder result = new StringBuilder("[").append(getPlain(0));
        for (int index = 1; index <= maximum; index++) {
            result.append(',').append(' ').append(getPlain(index));
        }
        return result.append(']').toString();
    }
}
