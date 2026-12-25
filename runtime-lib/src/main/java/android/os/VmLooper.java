package android.os;

/**
 * Runtime seam for the guest scheduler: thread identity, main Looper ownership,
 * clock access and idle pumping. Queue and Handler semantics stay in Java.
 */
public final class VmLooper {
    private VmLooper() {
    }

    public static native void prepare(boolean main);
    public static native Looper myLooper();
    public static native Looper getMainLooper();
    public static native Looper prepareForThread(Thread thread);
    public static native long uptimeMillis();
    public static native void noteIdleRun();
    public static native void wake();
    public static native boolean isPumping();
}
