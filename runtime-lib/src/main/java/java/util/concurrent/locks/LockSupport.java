package java.util.concurrent.locks;

/**
 * Guest Java LockSupport semantics over the VM park/wake seam.
 */
public class LockSupport {
    private LockSupport() {
    }

    public static void unpark(Thread thread) {
        if (thread != null) VmParkHost.unpark(thread);
    }

    public static void park() {
        VmParkHost.park(false, 0L);
    }

    public static void park(Object blocker) {
        Thread thread = Thread.currentThread();
        setBlocker(thread, blocker);
        VmParkHost.park(false, 0L);
        if (thread.vmGetParkBlocker() == blocker) setBlocker(thread, null);
    }

    public static void parkNanos(long nanos) {
        if (nanos > 0L) VmParkHost.park(false, nanos);
    }

    public static void parkNanos(Object blocker, long nanos) {
        if (nanos > 0L) {
            Thread thread = Thread.currentThread();
            setBlocker(thread, blocker);
            VmParkHost.park(false, nanos);
            if (thread.vmGetParkBlocker() == blocker) setBlocker(thread, null);
        }
    }

    public static void parkUntil(long deadline) {
        VmParkHost.park(true, deadline);
    }

    public static void parkUntil(Object blocker, long deadline) {
        Thread thread = Thread.currentThread();
        setBlocker(thread, blocker);
        VmParkHost.park(true, deadline);
        if (thread.vmGetParkBlocker() == blocker) setBlocker(thread, null);
    }

    public static Object getBlocker(Thread thread) {
        if (thread == null) throw new NullPointerException("thread");
        return thread.vmGetParkBlocker();
    }

    public static void setCurrentBlocker(Object blocker) {
        setBlocker(Thread.currentThread(), blocker);
    }

    static void setBlocker(Thread thread, Object blocker) {
        if (thread == null) throw new NullPointerException("thread");
        thread.vmSetParkBlocker(blocker);
    }
}
