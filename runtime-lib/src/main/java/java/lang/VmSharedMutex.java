package java.lang;

/**
 * Narrow Guest Java facade for the VM-owned reader/writer mutex primitive.
 */
public final class VmSharedMutex implements AutoCloseable {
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

    public void lockShared() {
        ensureOpen();
        nativeLockShared(nativeHandle);
    }

    public boolean tryLockShared() {
        ensureOpen();
        return nativeTryLockShared(nativeHandle);
    }

    public void unlockShared() {
        ensureOpen();
        nativeUnlockShared(nativeHandle);
    }

    @Override
    public void close() {
        long handle = nativeHandle;
        nativeHandle = 0;
        if (handle != 0) nativeClose(handle);
    }

    private void ensureOpen() {
        if (nativeHandle == 0) {
            throw new IllegalStateException("VmSharedMutex is closed");
        }
    }

    private static native long nativeCreate();
    private static native void nativeLock(long handle);
    private static native boolean nativeTryLock(long handle);
    private static native void nativeUnlock(long handle);
    private static native void nativeLockShared(long handle);
    private static native boolean nativeTryLockShared(long handle);
    private static native void nativeUnlockShared(long handle);
    private static native void nativeClose(long handle);
}
