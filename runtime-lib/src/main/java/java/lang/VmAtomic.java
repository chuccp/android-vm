package java.lang;

/**
 * Narrow Guest Java facade for the VM-owned generic atomic primitive.
 *
 * <p>All operation and memory-order semantics are implemented by the native
 * runtime primitive library. This class only owns its native handle.
 */
public final class VmAtomic<T> implements AutoCloseable {
    private long nativeHandle;

    public VmAtomic() {
        this(null);
    }

    public VmAtomic(T initialValue) {
        nativeHandle = nativeCreate(initialValue);
    }

    @SuppressWarnings("unchecked")
    public T get() {
        ensureOpen();
        return (T) nativeGet(nativeHandle);
    }

    public void set(T value) {
        ensureOpen();
        nativeSet(nativeHandle, value);
    }

    @SuppressWarnings("unchecked")
    public T getAndSet(T value) {
        ensureOpen();
        return (T) nativeGetAndSet(nativeHandle, value);
    }

    public boolean compareAndSet(T expected, T update) {
        ensureOpen();
        return nativeCompareAndSet(nativeHandle, expected, update);
    }

    public boolean weakCompareAndSet(T expected, T update) {
        ensureOpen();
        return nativeWeakCompareAndSet(nativeHandle, expected, update);
    }

    public boolean isOpen() {
        return nativeHandle != 0;
    }

    @Override
    public void close() {
        long handle = nativeHandle;
        nativeHandle = 0;
        if (handle != 0) nativeClose(handle);
    }

    private void ensureOpen() {
        if (nativeHandle == 0) {
            throw new IllegalStateException("VmAtomic is closed");
        }
    }

    private static native long nativeCreate(Object initialValue);
    private static native Object nativeGet(long handle);
    private static native void nativeSet(long handle, Object value);
    private static native Object nativeGetAndSet(long handle, Object value);
    private static native boolean nativeCompareAndSet(
            long handle, Object expected, Object update);
    private static native boolean nativeWeakCompareAndSet(
            long handle, Object expected, Object update);
    private static native void nativeClose(long handle);
}
