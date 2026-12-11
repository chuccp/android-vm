package java.lang;

/**
 * Narrow Guest Java facade for the VM-owned condition variable primitive.
 *
 * <p>The caller must own the supplied {@link VmMutex}. Native code releases and
 * reacquires that mutex using the runtime wait queue.
 */
public final class VmCondVar implements AutoCloseable {
    private long nativeHandle = nativeCreate();

    public void await(VmMutex mutex) throws InterruptedException {
        ensureOpen();
        if (mutex == null) throw new NullPointerException("mutex");
        nativeAwait(nativeHandle, mutex.hostHandle());
    }

    /**
     * @return true when signalled, false when the timeout expires.
     */
    public boolean await(VmMutex mutex, long millis) throws InterruptedException {
        ensureOpen();
        if (millis < 0) {
            throw new IllegalArgumentException("timeout value is negative");
        }
        return nativeAwaitTimeout(nativeHandle, mutex.hostHandle(), millis);
    }

    public void signal() {
        ensureOpen();
        nativeSignal(nativeHandle);
    }

    public void signalAll() {
        ensureOpen();
        nativeSignalAll(nativeHandle);
    }

    @Override
    public void close() {
        long handle = nativeHandle;
        nativeHandle = 0;
        if (handle != 0) nativeClose(handle);
    }

    private void ensureOpen() {
        if (nativeHandle == 0) {
            throw new IllegalStateException("VmCondVar is closed");
        }
    }

    private static native long nativeCreate();
    private static native void nativeAwait(long handle, long mutexHandle)
            throws InterruptedException;
    private static native boolean nativeAwaitTimeout(
            long handle, long mutexHandle, long millis) throws InterruptedException;
    private static native void nativeSignal(long handle);
    private static native void nativeSignalAll(long handle);
    private static native void nativeClose(long handle);
}
