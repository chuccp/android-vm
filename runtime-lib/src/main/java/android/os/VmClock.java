package android.os;

/** Native clock seam. */
public final class VmClock {
    private VmClock() {
    }

    public static native long uptimeMillis();
    public static native long elapsedRealtime();
    public static native long elapsedRealtimeNanos();
    public static native void sleep(long millis);
}
