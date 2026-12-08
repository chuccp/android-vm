package android.os;

/** Guest clock facade over the native monotonic/wall clock seam. */
public final class SystemClock {
    private SystemClock() {
    }

    public static long uptimeMillis() {
        return VmClock.uptimeMillis();
    }

    public static long elapsedRealtime() {
        return VmClock.elapsedRealtime();
    }

    public static long elapsedRealtimeNanos() {
        return VmClock.elapsedRealtimeNanos();
    }

    public static void sleep(long millis) {
        VmClock.sleep(millis);
    }
}
