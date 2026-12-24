package java.lang;

/**
 * Narrow Guest Java seam for operations owned by the VM scheduler.
 *
 * <p>The public Thread state machine will live in java.lang.Thread. This class
 * only exposes operations that need GuestTask, monitor, safepoint or native
 * thread integration.
 */
public final class VmThread {
    private VmThread() {
    }

    static native long initialize(Thread thread, boolean daemon);

    static native long initializeMain(Thread thread);

    static native Thread currentThread();

    static native boolean start(Thread thread);

    static native void setDaemon(Thread thread, boolean daemon);

    static native void setPriority(Thread thread, int priority);

    static native boolean isAlive(Thread thread);

    static native void join(Thread thread, long millis, int nanos)
            throws InterruptedException;

    static native void interrupt(Thread thread);

    static native boolean isInterrupted(Thread thread, boolean clear);

    static native void sleep(long millis, int nanos)
            throws InterruptedException;

    static native void yield();

    static native void onSpinWait();

    static native int getState(Thread thread, boolean started);

    static native StackTraceElement[] getStackTrace(Thread thread);

    static native void release(Thread thread);
}
