package android.app;

/** Narrow host seam for system notification delivery. */
public final class VmHostNotifications {
    private VmHostNotifications() {
    }

    public static native void post(int id, String tag, String channel,
                                   String title, String text,
                                   int flags, int priority);

    public static native void cancel(int id, String tag);

    public static native void cancelAll();

    public static native void createChannel(String id, String name, int importance);

    public static native void deleteChannel(String id);
}
