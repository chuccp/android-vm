package java.util.concurrent.atomic;

import java.io.Serializable;
import java.lang.VmFence;

/** Boolean value with VM-owned atomic semantics. */
public class AtomicBoolean implements Serializable {
    private static final long serialVersionUID = 4654671469794556979L;

    private volatile boolean value;

    public AtomicBoolean(boolean initialValue) {
        value = initialValue;
    }

    public AtomicBoolean() {
    }

    public final boolean get() {
        return value;
    }

    public final void set(boolean newValue) {
        value = newValue;
    }

    public final void lazySet(boolean newValue) {
        setRelease(newValue);
    }

    public final boolean compareAndSet(boolean expectedValue, boolean newValue) {
        synchronized (this) {
            if (value != expectedValue) return false;
            value = newValue;
            return true;
        }
    }

    public final boolean weakCompareAndSet(boolean expectedValue, boolean newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetPlain(boolean expectedValue, boolean newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetAcquire(boolean expectedValue, boolean newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetRelease(boolean expectedValue, boolean newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean weakCompareAndSetVolatile(boolean expectedValue, boolean newValue) {
        return compareAndSet(expectedValue, newValue);
    }

    public final boolean getAndSet(boolean newValue) {
        synchronized (this) {
            boolean previous = value;
            value = newValue;
            return previous;
        }
    }

    public final boolean compareAndExchange(boolean expectedValue, boolean newValue) {
        while (true) {
            boolean current = get();
            if (current != expectedValue) return current;
            if (compareAndSet(current, newValue)) return expectedValue;
        }
    }

    public final boolean compareAndExchangeAcquire(
            boolean expectedValue, boolean newValue) {
        return compareAndExchange(expectedValue, newValue);
    }

    public final boolean compareAndExchangeRelease(
            boolean expectedValue, boolean newValue) {
        return compareAndExchange(expectedValue, newValue);
    }

    public final boolean getPlain() {
        return value;
    }

    public final void setPlain(boolean newValue) {
        value = newValue;
    }

    public final boolean getOpaque() {
        return value;
    }

    public final void setOpaque(boolean newValue) {
        value = newValue;
    }

    public final boolean getAcquire() {
        boolean current = value;
        VmFence.acquire();
        return current;
    }

    public final void setRelease(boolean newValue) {
        value = newValue;
        VmFence.release();
    }

    @Override
    public String toString() {
        return Boolean.toString(get());
    }
}
