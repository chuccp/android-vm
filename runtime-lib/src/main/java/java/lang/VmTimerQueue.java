package java.lang;

/**
 * Narrow Guest Java facade for the VM-owned timer queue.
 *
 * <p>Deadlines use the runtime monotonic clock in nanoseconds. Scheduling the
 * same key again invalidates the previous generation.
 */
public final class VmTimerQueue implements AutoCloseable {
    private long nativeHandle = nativeCreate();

    /**
     * Schedules one timer. Key zero is reserved and rejected.
     */
    public boolean schedule(long key, long deadlineNanos, long payload) {
        ensureOpen();
        if (key == 0L) {
            throw new IllegalArgumentException("key must be non-zero");
        }
        return nativeSchedule(nativeHandle, key, deadlineNanos, payload);
    }

    public boolean cancel(long key) {
        ensureOpen();
        if (key == 0L) return false;
        return nativeCancel(nativeHandle, key);
    }

    /**
     * Polls one expired timer into output as [key, generation, payload].
     */
    public boolean pollExpired(long nowNanos, long[] output) {
        ensureOpen();
        if (output == null || output.length < 3) {
            throw new IllegalArgumentException("output must have length >= 3");
        }
        return nativePollExpired(nativeHandle, nowNanos, output);
    }

    /**
     * @return the next monotonic deadline in nanoseconds, or Long.MAX_VALUE
     *         when the queue is empty.
     */
    public long nextDeadlineNanos() {
        ensureOpen();
        return nativeNextDeadlineNanos(nativeHandle);
    }

    public int size() {
        ensureOpen();
        return nativeSize(nativeHandle);
    }

    public void clear() {
        ensureOpen();
        nativeClear(nativeHandle);
    }

    @Override
    public void close() {
        long handle = nativeHandle;
        nativeHandle = 0;
        if (handle != 0) nativeClose(handle);
    }

    private void ensureOpen() {
        if (nativeHandle == 0) {
            throw new IllegalStateException("VmTimerQueue is closed");
        }
    }

    private static native long nativeCreate();
    private static native boolean nativeSchedule(
            long handle, long key, long deadlineNanos, long payload);
    private static native boolean nativeCancel(long handle, long key);
    private static native boolean nativePollExpired(
            long handle, long nowNanos, long[] output);
    private static native long nativeNextDeadlineNanos(long handle);
    private static native int nativeSize(long handle);
    private static native void nativeClear(long handle);
    private static native void nativeClose(long handle);
}
