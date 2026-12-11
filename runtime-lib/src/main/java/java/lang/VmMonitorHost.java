package java.lang;

/**
 * Narrow Guest Java seam for Object monitor operations.
 *
 * <p>Java code owns argument validation, wait loops and reentrant lock
 * composition. The VM owns the actual monitor owner/waiter table and scheduler
 * wake-up.
 */
final class VmMonitorHost {
    private VmMonitorHost() {
    }

    static native void enter(Object object);

    static native void exit(Object object);

    static native void wait(Object object, long millis, int nanos)
            throws InterruptedException;

    static native void notify(Object object);

    static native void notifyAll(Object object);

    static native boolean holdsLock(Object object);
}
