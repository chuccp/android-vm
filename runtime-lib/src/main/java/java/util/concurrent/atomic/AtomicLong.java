package java.util.concurrent.atomic;

import java.io.Serializable;
import java.lang.VmFence;
import java.util.function.LongBinaryOperator;
import java.util.function.LongUnaryOperator;

/** Long value with VM-owned atomic semantics. */
public class AtomicLong extends Number implements Serializable {
    private static final long serialVersionUID = 1927816293512124184L;

    private volatile long value;

    public AtomicLong(long initialValue) {
        value = initialValue;
    }

    public AtomicLong() {
    }

    public final long get() {
        return value;
    }

    public final void set(long newValue) {
        value = newValue;
    }

    public final void lazySet(long newValue) {
        setRelease(newValue);
    }

    public final long getAndSet(long newValue) {
        synchronized (this) {
            long previous = value;
            value = newValue;
            return previous;
        }
    }

    public final boolean compareAndSet(long expectedValue, long newValue) {
        synchronized (this) {
            if (value != expectedValue) return false;
            value = newValue;
            return true;
        }
    }

    public final boolean weakCompareAndSet(long expectedValue, long newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetPlain(long expectedValue, long newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetAcquire(long expectedValue, long newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetRelease(long expectedValue, long newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetVolatile(long expectedValue, long newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final long compareAndExchange(long expectedValue, long newValue) {
        while (true) {
            long current = get();
            if (current != expectedValue) return current;
            if (compareAndSet(current, newValue)) return expectedValue;
        }
    }

    public final long compareAndExchangeAcquire(long expectedValue, long newValue) {
        return compareAndExchange(expectedValue, newValue);
    }

    public final long compareAndExchangeRelease(long expectedValue, long newValue) {
        return compareAndExchange(expectedValue, newValue);
    }

    public final long getPlain() {
        return value;
    }

    public final void setPlain(long newValue) {
        value = newValue;
    }

    public final long getOpaque() {
        return value;
    }

    public final void setOpaque(long newValue) {
        value = newValue;
    }

    public final long getAcquire() {
        long current = value;
        VmFence.acquire();
        return current;
    }

    public final void setRelease(long newValue) {
        value = newValue;
        VmFence.release();
    }

    public final long getAndIncrement() {
        return getAndAdd(1L);
    }

    public final long getAndDecrement() {
        return getAndAdd(-1L);
    }

    public final long getAndAdd(long delta) {
        while (true) {
            long previous = get();
            if (compareAndSet(previous, previous + delta)) return previous;
        }
    }

    public final long incrementAndGet() {
        return addAndGet(1L);
    }

    public final long decrementAndGet() {
        return addAndGet(-1L);
    }

    public final long addAndGet(long delta) {
        while (true) {
            long previous = get();
            long next = previous + delta;
            if (compareAndSet(previous, next)) return next;
        }
    }

    public final long getAndUpdate(LongUnaryOperator updateFunction) {
        long previous;
        long next;
        do {
            previous = get();
            next = updateFunction.applyAsLong(previous);
        } while (!compareAndSet(previous, next));
        return previous;
    }

    public final long updateAndGet(LongUnaryOperator updateFunction) {
        long previous;
        long next;
        do {
            previous = get();
            next = updateFunction.applyAsLong(previous);
        } while (!compareAndSet(previous, next));
        return next;
    }

    public final long getAndAccumulate(
            long update, LongBinaryOperator accumulatorFunction) {
        long previous;
        long next;
        do {
            previous = get();
            next = accumulatorFunction.applyAsLong(previous, update);
        } while (!compareAndSet(previous, next));
        return previous;
    }

    public final long accumulateAndGet(
            long update, LongBinaryOperator accumulatorFunction) {
        long previous;
        long next;
        do {
            previous = get();
            next = accumulatorFunction.applyAsLong(previous, update);
        } while (!compareAndSet(previous, next));
        return next;
    }

    @Override
    public int intValue() {
        return (int) get();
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
        return Long.toString(get());
    }
}
