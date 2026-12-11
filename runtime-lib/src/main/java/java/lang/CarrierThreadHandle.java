package java.lang;

/**
 * Narrow Guest Java facade for a VM carrier OS thread handle.
 *
 * <p>This handle owns OS thread lifetime only. Java Thread identity and
 * scheduling remain properties of the Guest runtime.
 */
public final class CarrierThreadHandle implements AutoCloseable {
    private long nativeHandle = nativeCreate();

    public boolean start(Runnable task) {
        ensureOpen();
        if (task == null) throw new NullPointerException("task");
        return nativeStart(nativeHandle, task);
    }

    public boolean join() {
        ensureOpen();
        return nativeJoin(nativeHandle);
    }

    public boolean detach() {
        ensureOpen();
        return nativeDetach(nativeHandle);
    }

    public boolean isJoinable() {
        ensureOpen();
        return nativeIsJoinable(nativeHandle);
    }

    public boolean isExternal() {
        ensureOpen();
        return nativeIsExternal(nativeHandle);
    }

    public long threadId() {
        ensureOpen();
        return nativeThreadId(nativeHandle);
    }

    public static long currentThreadId() {
        return nativeCurrentThreadId();
    }

    public static int hardwareConcurrency() {
        return nativeHardwareConcurrency();
    }

    @Override
    public void close() {
        long handle = nativeHandle;
        nativeHandle = 0;
        if (handle != 0) nativeClose(handle);
    }

    private void ensureOpen() {
        if (nativeHandle == 0) {
            throw new IllegalStateException("CarrierThreadHandle is closed");
        }
    }

    private static native long nativeCreate();
    private static native boolean nativeStart(long handle, Runnable task);
    private static native boolean nativeJoin(long handle);
    private static native boolean nativeDetach(long handle);
    private static native boolean nativeIsJoinable(long handle);
    private static native boolean nativeIsExternal(long handle);
    private static native long nativeThreadId(long handle);
    private static native long nativeCurrentThreadId();
    private static native int nativeHardwareConcurrency();
    private static native void nativeClose(long handle);
}
