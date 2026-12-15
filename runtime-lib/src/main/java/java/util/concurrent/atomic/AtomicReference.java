package java.util.concurrent.atomic;

import java.io.Serializable;
import java.lang.VmFence;
import java.util.function.BinaryOperator;
import java.util.function.UnaryOperator;

/**
 * Object reference with VM-owned atomic semantics.
 *
 * <p>Core load/store/CAS methods are bound to native field atomics by
 * BindWellKnownNatives. Composite update operations run in the Guest VM and
 * express their loops through compareAndSet.
 */
public class AtomicReference<V> implements Serializable {
    private static final long serialVersionUID = -1848883965231344442L;

    private volatile V value;

    public AtomicReference(V initialValue) {
        value = initialValue;
    }

    public AtomicReference() {
    }

    public final V get() {
        return value;
    }

    public final void set(V newValue) {
        value = newValue;
    }

    public final void lazySet(V newValue) {
        setRelease(newValue);
    }

    public final boolean compareAndSet(V expectedValue, V newValue) {
        synchronized (this) {
            if (value != expectedValue) return false;
            value = newValue;
            return true;
        }
    }

    public final boolean weakCompareAndSet(V expectedValue, V newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetPlain(V expectedValue, V newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetAcquire(V expectedValue, V newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetRelease(V expectedValue, V newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetVolatile(V expectedValue, V newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final V getAndSet(V newValue) {
        synchronized (this) {
            V previous = value;
            value = newValue;
            return previous;
        }
    }

    public final V getAndSetAcquire(V newValue) {
        return getAndSet(newValue);
    }

    public final V getAndSetRelease(V newValue) {
        return getAndSet(newValue);
    }

    public final V compareAndExchange(V expectedValue, V newValue) {
        while (true) {
            V current = get();
            if (current != expectedValue) return current;
            if (compareAndSet(current, newValue)) return expectedValue;
        }
    }

    public final V compareAndExchangeAcquire(V expectedValue, V newValue) {
        return compareAndExchange(expectedValue, newValue);
    }

    public final V compareAndExchangeRelease(V expectedValue, V newValue) {
        return compareAndExchange(expectedValue, newValue);
    }

    public final V getPlain() {
        return value;
    }

    public final void setPlain(V newValue) {
        value = newValue;
    }

    public final V getOpaque() {
        return value;
    }

    public final void setOpaque(V newValue) {
        value = newValue;
    }

    public final V getAcquire() {
        V current = value;
        VmFence.acquire();
        return current;
    }

    public final void setRelease(V newValue) {
        value = newValue;
        VmFence.release();
    }

    public final V getAndUpdate(UnaryOperator<V> updateFunction) {
        V previous;
        V next;
        do {
            previous = get();
            next = updateFunction.apply(previous);
        } while (!compareAndSet(previous, next));
        return previous;
    }

    public final V updateAndGet(UnaryOperator<V> updateFunction) {
        V previous;
        V next;
        do {
            previous = get();
            next = updateFunction.apply(previous);
        } while (!compareAndSet(previous, next));
        return next;
    }

    public final V getAndAccumulate(
            V update, BinaryOperator<V> accumulatorFunction) {
        V previous;
        V next;
        do {
            previous = get();
            next = accumulatorFunction.apply(previous, update);
        } while (!compareAndSet(previous, next));
        return previous;
    }

    public final V accumulateAndGet(
            V update, BinaryOperator<V> accumulatorFunction) {
        V previous;
        V next;
        do {
            previous = get();
            next = accumulatorFunction.apply(previous, update);
        } while (!compareAndSet(previous, next));
        return next;
    }

    @Override
    public String toString() {
        return String.valueOf(get());
    }
}
