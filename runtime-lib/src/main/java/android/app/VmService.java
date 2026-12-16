package android.app;

/** VM seam for guest Service runtime-record operations. */
public final class VmService {
    private VmService() {
    }

    public static native void stopSelf(Service service);

    public static native void stopSelf(Service service, int startId);

    public static native boolean stopSelfResult(Service service, int startId);

    public static native void startForeground(Service service, int id,
                                              Notification notification);

    public static native void stopForeground(Service service, int flags);

    public static native boolean isForeground(Service service);
}
