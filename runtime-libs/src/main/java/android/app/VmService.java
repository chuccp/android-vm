package android.app;

/** Scheduler seam for the native GuestServiceRuntime record. */
public final class VmService {
    private VmService() {
    }

    public static native void stopSelf(Service service);
    public static native boolean stopSelfResult(Service service);
    public static native void startForeground(Service service, int id,
                                              Notification notification);
    public static native void stopForeground(Service service);
    public static native boolean isForeground(Service service);
}
