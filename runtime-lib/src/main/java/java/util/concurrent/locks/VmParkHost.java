package java.util.concurrent.locks;

/**
 * Narrow Guest Java seam for LockSupport parking.
 *
 * <p>Permit and blocker state live on Thread. This seam only bridges the
 * scheduler wait/wake and interrupt mechanics.
 */
final class VmParkHost {
    private VmParkHost() {
    }

    static native void park(boolean isAbsolute, long time);

    static native void unpark(Thread thread);
}
