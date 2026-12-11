package java.lang;

/**
 * Narrow Guest Java facade for the VM-owned mutex primitive.
 */
public final class VmMutex implements AutoCloseable {
    private long nativeHandle = nativeCreate();

    public void lock() {
        ensureOpen();
        nativeLock(nativeHandle);
    }

    public boolean tryLock() {
        ensureOpen();
        return nativeTryLock(nativeHandle);
    }

    public void unlock() {
        ensureOpen();
        nativeUnlock(nativeHandle);
    }

    public boolean isOpen() {
        return nativeHandle != 0;
    }

    long hostHandle() {
        ensureOpen();
        return nativeHandle;
    }

    @Override
    public void close() {
        long handle = nativeHandle;
        nativeHandle = 0;
        if (handle != 0) nativeClose(handle);
    }

    private void ensureOpen() {
        if (nativeHandle == 0) {
            throw new IllegalStateException("VmMutex is closed");
        }
    }

    private static native long nativeCreate();
    private static native void nativeLock(long handle);
    private static native boolean nativeTryLock(long handle);
    private static native void nativeUnlock(long handle);
    private static native void nativeClose(long handle);
}
