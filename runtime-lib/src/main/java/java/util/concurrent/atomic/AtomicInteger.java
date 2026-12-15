package java.util.concurrent.atomic;

import java.io.Serializable;
import java.lang.VmFence;
import java.util.function.IntBinaryOperator;
import java.util.function.IntUnaryOperator;

/** Integer value with VM-owned atomic semantics. */
public class AtomicInteger extends Number implements Serializable {
    private static final long serialVersionUID = 6214790243416807050L;

    private volatile int value;

    public AtomicInteger(int initialValue) {
        value = initialValue;
    }

    public AtomicInteger() {
    }

    public final int get() {
        return value;
    }

    public final void set(int newValue) {
        value = newValue;
    }

    public final void lazySet(int newValue) {
        setRelease(newValue);
    }

    public final int getAndSet(int newValue) {
        synchronized (this) {
            int previous = value;
            value = newValue;
            return previous;
        }
    }

    public final boolean compareAndSet(int expectedValue, int newValue) {
        synchronized (this) {
            if (value != expectedValue) return false;
            value = newValue;
            return true;
        }
    }

    public final boolean weakCompareAndSet(int expectedValue, int newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetPlain(int expectedValue, int newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetAcquire(int expectedValue, int newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetRelease(int expectedValue, int newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetVolatile(int expectedValue, int newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final int compareAndExchange(int expectedValue, int newValue) {
        while (true) {
            int current = get();
            if (current != expectedValue) return current;
            if (compareAndSet(current, newValue)) return expectedValue;
        }
    }

    public final int compareAndExchangeAcquire(int expectedValue, int newValue) {
        return compareAndExchange(expectedValue, newValue);
    }

    public final int compareAndExchangeRelease(int expectedValue, int newValue) {
        return compareAndExchange(expectedValue, newValue);
    }

    public final int getPlain() {
        return value;
    }

    public final void setPlain(int newValue) {
        value = newValue;
    }

    public final int getOpaque() {
        return value;
    }

    public final void setOpaque(int newValue) {
        value = newValue;
    }

    public final int getAcquire() {
        int current = value;
        VmFence.acquire();
        return current;
    }

    public final void setRelease(int newValue) {
        value = newValue;
        VmFence.release();
    }

    public final int getAndIncrement() {
        return getAndAdd(1);
    }

    public final int getAndDecrement() {
        return getAndAdd(-1);
    }

    public final int getAndAdd(int delta) {
        while (true) {
            int previous = get();
            if (compareAndSet(previous, previous + delta)) return previous;
        }
    }

    public final int incrementAndGet() {
        return addAndGet(1);
    }

    public final int decrementAndGet() {
        return addAndGet(-1);
    }

    public final int addAndGet(int delta) {
        while (true) {
            int previous = get();
            int next = previous + delta;
            if (compareAndSet(previous, next)) return next;
        }
    }

    public final int getAndUpdate(IntUnaryOperator updateFunction) {
        int previous;
        int next;
        do {
            previous = get();
            next = updateFunction.applyAsInt(previous);
        } while (!compareAndSet(previous, next));
        return previous;
    }

    public final int updateAndGet(IntUnaryOperator updateFunction) {
        int previous;
        int next;
        do {
            previous = get();
            next = updateFunction.applyAsInt(previous);
        } while (!compareAndSet(previous, next));
        return next;
    }

    public final int getAndAccumulate(
            int update, IntBinaryOperator accumulatorFunction) {
        int previous;
        int next;
        do {
            previous = get();
            next = accumulatorFunction.applyAsInt(previous, update);
        } while (!compareAndSet(previous, next));
        return previous;
    }

    public final int accumulateAndGet(
            int update, IntBinaryOperator accumulatorFunction) {
        int previous;
        int next;
        do {
            previous = get();
            next = accumulatorFunction.applyAsInt(previous, update);
        } while (!compareAndSet(previous, next));
        return next;
    }

    @Override
    public int intValue() {
        return get();
    }

    @Override
    public long longValue() {
        return get();
    }

    @Override
    public float floatValue() {
        return get();
    }

    @Override
    public double doubleValue() {
        return get();
    }

    @Override
    public String toString() {
        return Integer.toString(get());
    }
}
