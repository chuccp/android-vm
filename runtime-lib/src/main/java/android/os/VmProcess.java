package android.os;

/** Runtime seam for guest process identity (bound to VM intrinsics). */
public final class VmProcess {
    private VmProcess() {
    }

    public static native int myPid();

    public static native int myTid();

    public static native int myUid();

    public static native void killProcess(int pid);

    public static native String myProcessName();

    public static native String currentProcessName();

    public static native UserHandle myUserHandle();

    public static native void setThreadPriority(int priority);

    public static native void setThreadPriority(int tid, int priority);

    public static native int getThreadPriority(int tid);
}
