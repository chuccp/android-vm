package android.os;

/** Process identity and thread-priority facade. */
public class Process {
    public static final int SYSTEM_UID = 1000;
    public static final int THREAD_PRIORITY_DEFAULT = 0;
    public static final int THREAD_PRIORITY_BACKGROUND = 10;
    public static final int THREAD_PRIORITY_FOREGROUND = -2;

    public static int myPid() {
        return VmProcess.myPid();
    }

    public static int myTid() {
        return VmProcess.myTid();
    }

    public static int myUid() {
        return VmProcess.myUid();
    }

    public static String myProcessName() {
        return VmProcess.myProcessName();
    }

    public static int getUidForPid(int pid) {
        return VmProcess.myUid();
    }

    public static UserHandle myUserHandle() {
        return VmProcess.myUserHandle();
    }

    public static void setThreadPriority(int priority) {
    }

    public static void setThreadPriority(int tid, int priority) {
    }

    public static int getThreadPriority(int tid) {
        return 0;
    }
}
